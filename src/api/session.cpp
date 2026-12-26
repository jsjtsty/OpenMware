#include "api/session.h"
#include "api/frame_history.h"

#include "audio/audio.h"
#include "game/game_files.h"
#include "game/input.h"
#include "game/stage.h"
#include "game/texture.h"
#include "render/gpu.h"
#include "render/renderer2d.h"
#include "script/host.h"
#include "util/utf8_path.h"

#include <SDL3/SDL.h>
#include <ft2build.h>
#include FT_FREETYPE_H
extern "C" {
#include <libavutil/avutil.h>
}
#include <squirrel.h>
#include <zlib.h>
#include <zstd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace omw {

namespace {

// Restores the working directory when the session ends (the launcher keeps running in the same process on iOS).
struct CwdGuard {
	std::error_code ec;
	std::filesystem::path saved = std::filesystem::current_path(ec);
	~CwdGuard() {
		if (!saved.empty()) std::filesystem::current_path(saved, ec);
	}
};

#ifndef _WIN32
// Android and iOS run SDL in the launcher process. Capture native diagnostics for the session, then restore its streams.
class RunLog {
public:
	~RunLog() {
		flush();
		if (saved_out >= 0) { dup2(saved_out, STDOUT_FILENO); close(saved_out); }
		if (saved_err >= 0) { dup2(saved_err, STDERR_FILENO); close(saved_err); }
	}

	void start(const std::filesystem::path& path) {
		if (path.empty()) return;
		std::fflush(stdout);
		std::fflush(stderr);
		saved_out = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3);
		saved_err = fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3);
		const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
		if (fd >= 0 && saved_out >= 0 && saved_err >= 0 &&
			dup2(fd, STDOUT_FILENO) >= 0 && dup2(fd, STDERR_FILENO) >= 0) {
			enabled = true;
		} else if (saved_out >= 0) {
			dup2(saved_out, STDOUT_FILENO);
		}
		if (fd >= 0) close(fd);
	}

	void flush() const {
		if (!enabled) return;
		std::fflush(stdout);
		std::fflush(stderr);
	}

private:
	int saved_out = -1;
	int saved_err = -1;
	bool enabled = false;
};
#endif

void log_engine_info(const char* gpu_driver = nullptr, int width = 0, int height = 0) {
#ifndef OMW_VERSION
#define OMW_VERSION "dev"
#endif
	const int sdl_ver = SDL_GetVersion();
	const char* platform = SDL_GetPlatform();
	char target[128];
	if (gpu_driver) std::snprintf(target, sizeof(target), "%s (%s)", platform, gpu_driver);
	else std::snprintf(target, sizeof(target), "%s", platform);

	char size[32] = "";
	if (width > 0 && height > 0) std::snprintf(size, sizeof(size), " | %dx%d", width, height);

	const char* ffmpeg_ver =
#ifdef OMW_FFMPEG_VERSION
		OMW_FFMPEG_VERSION;
#else
		av_version_info();
#endif
	std::fprintf(stderr, "OpenMware %s | %s | SDL %d.%d.%d | FFmpeg %s | FreeType %d.%d.%d | zstd %s | zlib %s | %s%s\n",
				 OMW_VERSION, target,
				 SDL_VERSIONNUM_MAJOR(sdl_ver), SDL_VERSIONNUM_MINOR(sdl_ver), SDL_VERSIONNUM_MICRO(sdl_ver),
				 ffmpeg_ver,
				 FREETYPE_MAJOR, FREETYPE_MINOR, FREETYPE_PATCH,
				 ZSTD_versionString(),
				 zlibVersion(),
				 SQUIRREL_VERSION,
				 size);
}

int fail(std::string* error, int code, const std::string& message) {
	std::fprintf(stderr, "%s\n", message.c_str());
	if (error) *error = message;
	return code;
}

#if !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
bool resize_game_window(SDL_Window* window, int width, int height) {
	if (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) {
		if (!SDL_RestoreWindow(window) || !SDL_SyncWindow(window)) return false;
	}
	const SDL_DisplayID display = SDL_GetDisplayForWindow(window);
	SDL_Rect usable{};
	if (!SDL_GetDisplayUsableBounds(display, &usable)) return SDL_SetWindowSize(window, width, height);

	int top = 0, left = 0, bottom = 0, right = 0;
	SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
	const int max_width = std::max(1, usable.w - left - right);
	const int max_height = std::max(1, usable.h - top - bottom);
	// Fit both dimensions together so the renderer does not have to add bars after a one-axis clamp.
	const auto fit = [width, height](int available_width, int available_height) {
		const double scale = std::min({1.0, static_cast<double>(available_width) / width, static_cast<double>(available_height) / height});
		return SDL_Point{std::max(1, static_cast<int>(std::lround(width * scale))),
						 std::max(1, static_cast<int>(std::lround(height * scale)))};
	};
	auto size = fit(max_width, max_height);
	if (!SDL_SetWindowSize(window, size.x, size.y)) return false;
	// Some window managers reserve space for decorations even when SDL cannot report their size.
	if ((size.x != width || size.y != height) && SDL_SyncWindow(window)) {
		int actual_width = 0, actual_height = 0;
		if (SDL_GetWindowSize(window, &actual_width, &actual_height) && actual_width > 0 && actual_height > 0 &&
			(actual_width < size.x || actual_height < size.y)) {
			size = fit(std::min(actual_width, size.x), std::min(actual_height, size.y));
			if (!SDL_SetWindowSize(window, size.x, size.y)) return false;
		}
	}

	int x = 0, y = 0;
	if (SDL_GetWindowPosition(window, &x, &y)) {
		const int target_x = std::clamp(x, usable.x + left, usable.x + left + max_width - size.x);
		const int target_y = std::clamp(y, usable.y + top, usable.y + top + max_height - size.y);
		if (target_x != x || target_y != y) SDL_SetWindowPosition(window, target_x, target_y);
	}
	return true;
}

void apply_window_config(SDL_Window* window, AppState& app) {
	bool fullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
	if (const auto it = app.config.find("FullScreen"); it != app.config.end() && fullscreen != (it->second != 0)) {
		if (SDL_SetWindowFullscreen(window, it->second != 0) && SDL_SyncWindow(window))
			fullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
		else
			std::fprintf(stderr, "cannot change fullscreen mode: %s\n", SDL_GetError());
	}
	app.full_screen = fullscreen;
	// Keep the requested windowed size until we leave fullscreen.
	if (!fullscreen && app.window.resize_pending) {
		if (resize_game_window(window, app.window.width, app.window.height))
			app.window.resize_pending = false;
		else
			std::fprintf(stderr, "cannot resize game window: %s\n", SDL_GetError());
	}
}
#endif

// The same session advances from a desktop loop or from UIKit's display link.
class Session {
public:
	explicit Session(const RunOptions& options) : opt(options) {}
	~Session();
	int start(std::string* error);
	bool tick(bool wait_when_idle);
	SDL_Window* window() const { return gpu.window; }

private:
	int start_script(std::string* error);
	bool finish_script();
	void clear_script();

	RunOptions opt;
	CwdGuard cwd;
#ifndef _WIN32
	RunLog log;
#endif
	GameFiles files;
	GpuContext gpu;
	Renderer2D renderer;
	AudioEngine audio;
	bool gpu_started = false;
	std::unique_ptr<Stage> stage;
	std::unique_ptr<ScriptHost> script;
	InputState input;
	DrawList items;
	FrameHistory history;
	std::string err;
	int frame = 0;
	int catch_up = 0;
	bool realtime = opt.frames < 0 && opt.shot.empty() && opt.shots_at.empty();
	bool mem_stats = std::getenv("OMW_MEMSTATS") != nullptr;
	bool render_all = std::getenv("OMW_RENDER_ALL") != nullptr;
	static constexpr Uint64 step_ns = 1000000000ull / 60;
	Uint64 last_ns = 0, acc_ns = step_ns;
};

Session::~Session() {
	clear_script();
	renderer.shutdown();
	audio.shutdown();
	if (gpu_started) gpu.shutdown();
}

int Session::start(std::string* error) {
#ifndef _WIN32
	log.start(opt.log_file);
#endif
	std::filesystem::path game_dir = opt.game_dir, keys = opt.keys, shaders = opt.shaders;
	if (!opt.data_dir.empty()) { // scripts use relative paths for saves; they land inside the data folder
		std::error_code ec;
#ifndef SDL_PLATFORM_ANDROID // on Android the shaders are an asset inside the APK, not a path
		shaders = std::filesystem::absolute(shaders, ec);
#endif
		if (!game_dir.empty()) game_dir = std::filesystem::absolute(game_dir, ec);
		keys = std::filesystem::absolute(keys, ec);
		std::filesystem::create_directories(opt.data_dir, ec);
		std::filesystem::current_path(opt.data_dir, ec);
		if (ec) std::fprintf(stderr, "cannot use data dir %s: %s\n", opt.data_dir.string().c_str(), ec.message().c_str());
	}

	if (!files.open(game_dir, keys, &err)) {
		log_engine_info();
		return fail(error, 1, "cannot open game files: " + err);
	}
	{ // older games carry their screen size in system.npk/setting.ini (SCREEN_WIDTH, SCREEN_HEIGHT)
		std::vector<uint8_t> ini;
		if (files.read("setting.ini", ini)) {
			const std::string text(ini.begin(), ini.end());
			auto value = [&](const char* key) {
				const auto at = text.find(key);
				return at == std::string::npos ? 0 : std::atoi(text.c_str() + text.find('=', at) + 1);
			};
			if (const int w = value("SCREEN_WIDTH"), h = value("SCREEN_HEIGHT"); w >= 320 && h >= 240) Stage::kWidth = w, Stage::kHeight = h;
		}
	}
	gpu_started = true;
	if (!gpu.init(opt.title.c_str(), Stage::kWidth, Stage::kHeight, shaders, &err, opt.window_scene)) {
		log_engine_info();
		return fail(error, 1, "init failed: " + err);
	}
	log_engine_info(SDL_GetGPUDeviceDriver(gpu.device), Stage::kWidth, Stage::kHeight);
	if (!renderer.init(gpu, files, &err)) return fail(error, 1, "renderer init failed: " + err);

	renderer.fonts().set_files(&files);
	if (!std::getenv("OMW_NOAUDIO") && !audio.init()) std::fprintf(stderr, "no audio device (%s); sound runs silently\n", SDL_GetError());
	return start_script(error);
}

int Session::start_script(std::string* error) {
	stage = std::make_unique<Stage>();
	script = std::make_unique<ScriptHost>(*files.archive("script"));
	auto& host = *script;
	host.stage = stage.get();
	host.renderer = &renderer;
	host.audio = &audio;
	host.files = &files;
#if !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
	host.app.full_screen = (SDL_GetWindowFlags(gpu.window) & SDL_WINDOW_FULLSCREEN) != 0;
	host.app.config["FullScreen"] = host.app.full_screen;
	host.apply_window_config = [&](AppState& app) { apply_window_config(gpu.window, app); };
#endif
	host.enable_discovery();
	host.verbose = opt.trace;
	if (files.legacy()) host.color_scale = 1000.f;

	if (!host.import("media/script/main.nut", &err))
		return fail(error, 1, "boot failed: " + err);
	input = InputState{};
	history.invalidate();
	host.input = &input;
	last_ns = SDL_GetTicksNS();
	acc_ns = step_ns;
	catch_up = 0;
	return 0;
}

void Session::clear_script() {
	if (script) {
		script->renderer = nullptr;
		script->audio = nullptr;
	}
	items.clear();
	script.reset();
	stage.reset();
}

bool Session::finish_script() {
	auto& host = *script;
	if (const char* code = std::getenv("OMW_EVAL_END")) host.debug_eval(code);
	if (opt.trace) std::printf("audio peak %.3f\n", audio.peak());
	std::printf("stubs called:\n");
	for (const auto& [name, n] : host.stub_calls) std::printf("  %5d  %s\n", n, name.c_str());
	return false;
}

bool Session::tick(bool wait_when_idle) {
	if (opt.frames >= 0 && frame >= opt.frames) return finish_script();
	auto& host = *script;
	auto& stage = *this->stage;
	bool present = true;
	// Fixed 60 Hz logic. UIKit owns its display link, so only the standalone loop sleeps.
	if (realtime) {
		const Uint64 now = SDL_GetTicksNS();
		acc_ns += std::min<Uint64>(now - last_ns, 250000000ull);
		last_ns = now;
		if (acc_ns < step_ns) {
			if (wait_when_idle) SDL_DelayNS(step_ns - acc_ns);
			return true;
		}
		acc_ns -= step_ns;
		present = acc_ns < step_ns || ++catch_up >= 4;
		if (present) catch_up = 0;
	}
	for (const auto& [f, k] : opt.taps)
		if (f == frame) input.tap_key(k);
	for (const auto& [f, k] : opt.holds)
		if (f == frame) input.hold_key(k);
	for (const auto& [f, code] : opt.evals)
		if (f == frame) host.debug_eval(code.c_str());
	for (const auto& e : opt.eval_every)
		if (e.period > 0 && frame >= e.first && (frame - e.first) % e.period == 0) host.debug_eval(e.code.c_str());
	for (const auto& c : opt.mouse_cmds)
		if (c.frame == frame) {
			input.set_cursor(c.x, c.y);
			if (c.click) input.tap_mouse(c.button);
		}
	for (const auto& c : opt.touch_cmds) {
		const int elapsed = frame - c.frame;
		if (elapsed < 0 || elapsed > c.frames) continue;
		if (elapsed && elapsed < c.frames && c.x == c.end_x && c.y == c.end_y) continue;
		const float progress = c.frames > 1 ? std::min(1.f, float(elapsed) / (c.frames - 1)) : 0.f;
		const float x = c.x + (c.end_x - c.x) * progress;
		const float y = c.y + (c.end_y - c.y) * progress;
		int ww = 0, wh = 0;
		SDL_GetWindowSize(gpu.window, &ww, &wh);
		const float s = std::min(static_cast<float>(ww) / Stage::kWidth, static_cast<float>(wh) / Stage::kHeight);
		SDL_Event ev{};
		ev.type = elapsed == 0 ? SDL_EVENT_FINGER_DOWN : elapsed == c.frames ? SDL_EVENT_FINGER_UP : SDL_EVENT_FINGER_MOTION;
		ev.tfinger.touchID = 1;
		ev.tfinger.fingerID = 1 + (&c - opt.touch_cmds.data()); // each --touch is its own finger
		ev.tfinger.x = ((ww - Stage::kWidth * s) * 0.5f + x * s) / ww;
		ev.tfinger.y = ((wh - Stage::kHeight * s) * 0.5f + y * s) / wh;
		SDL_PushEvent(&ev);
	}
	for (const auto& c : opt.auto_clicks)
		if (frame >= c.first && (frame - c.first) % c.period == 0) {
			input.set_cursor(c.x, c.y);
			input.tap_mouse();
		}
	input.poll(gpu.window, Stage::kWidth, Stage::kHeight, 1000.f / 60.f);
	if (input.redraw) history.invalidate();
	stage.update_pointer(input.mouse_x, input.mouse_y);
	if (!host.resume_frame(&err)) {
		std::fprintf(stderr, "script error at frame %d: %s\n", frame, err.c_str());
		return finish_script();
	}
	stage.update(1000.f / 60.f);
	audio.update(1000.f / 60.f);
	if (mem_stats && frame % 3000 == 0) {
		const auto cs = renderer.cache_stats();
		std::printf("[mem] frame %d: sprites %zu, textures kept %zu (%zu MB) of %zu keys, dynamic %zu\n", frame, stage.size(), cs.kept,
					cs.kept_bytes >> 20, cs.keys, cs.dynamic);
	}
	stage.build_draw_list(items);
	// A screen capture that has no picture yet is taken by the renderer, so this frame is drawn even when behind.
	if (!present) {
		for (const RenderPass& p : items)
			for (const DrawItem& d : p.items)
				if (d.snap == DrawItem::Snap::Capture && d.texture && d.texture->copies == 0) present = true;
	}
	for (const auto& [f, path] : opt.shots_at)
		if (f == frame) renderer.save_frame_png(items, path_from_utf8(path));
	const bool last = opt.frames >= 0 && frame == opt.frames - 1;
	if (last && !opt.shot.empty()) {
		if (opt.trace) {
			stage.dump();
			for (const RenderPass& p : items)
				std::printf("  pass op=%d target=%d temp=%d in=%d %dx%d items=%zu\n", static_cast<int>(p.op), p.target ? 1 : 0, p.temp_target, p.in_temp,
							p.w, p.h, p.items.size());
		}
		renderer.save_frame_png(items, path_from_utf8(opt.shot));
		std::printf("saved %s (%zu quads, %zu sprites)\n", opt.shot.c_str(), items.empty() ? size_t(0) : items.back().items.size(), stage.size());
	} else if ((render_all || (opt.shot.empty() && opt.shots_at.empty())) && present) {
		if (!realtime || render_all) {
			renderer.render_frame(items);
		} else {
			const bool visible = !(SDL_GetWindowFlags(gpu.window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED));
			if (history.needs_draw(items, renderer.texture_revision(), visible)) {
				if (renderer.render_frame(items) && visible) history.presented(items, renderer.texture_revision());
				else history.invalidate();
			}
		}
	}
	frame++;
#ifndef _WIN32
	log.flush();
#endif
	return (!input.quit && !host.app.closing) || finish_script();
}

#if defined(SDL_PLATFORM_IOS)
struct IosSession {
	Session session;
	SessionCompletion completion;
	void* context;
};

std::unique_ptr<IosSession> ios_session;

void tick_ios_session(void*) {
	if (ios_session->session.tick(false)) return;
	SDL_SetiOSAnimationCallback(ios_session->session.window(), 1, nullptr, nullptr);
	const auto done = ios_session->completion;
	void* context = ios_session->context;
	ios_session.reset();
	SDL_SetiOSEventPump(true);
	done(context, nullptr);
}
#endif

} // namespace

int run_session(const RunOptions& opt, std::string* error) {
#if defined(SDL_PLATFORM_IOS)
	if (ios_session) return fail(error, 1, "a game is already running");
#endif
	Session session(opt);
	if (const int rc = session.start(error)) return rc;
	while (session.tick(true)) {}
	return 0;
}

#if defined(SDL_PLATFORM_IOS)
int start_ios_session(const RunOptions& opt, SessionCompletion completion, void* context, std::string* error) {
	if (ios_session) return fail(error, 1, "a game is already running");
	auto run = std::unique_ptr<IosSession>(new IosSession{Session(opt), completion, context});
	if (const int rc = run->session.start(error)) return rc;
	// UIKit delivers touches and orientation changes between display-link callbacks.
	if (!SDL_SetiOSAnimationCallback(run->session.window(), 1, tick_ios_session, nullptr))
		return fail(error, 1, SDL_GetError());
	SDL_SetiOSEventPump(false);
	ios_session = std::move(run);
	return 0;
}
#endif

} // namespace omw
