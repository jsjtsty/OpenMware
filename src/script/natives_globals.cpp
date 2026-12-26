// Global native functions of the script runtime (the ones InitializeSquirrelRuntime registers in the original exe).
#include "game/input.h"
#include "game/stage.h"
#include "game/text_markup.h"
#include "script/bind.h"
#include "script/host.h"

#include <SDL3/SDL_misc.h>
#include <SDL3/SDL_stdinc.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <string_view>

namespace omw {
namespace {

std::mt19937& rng() {
	static std::mt19937 r{std::random_device{}()};
	return r;
}

SQInteger screen_width(HSQUIRRELVM v) { sq_pushinteger(v, Stage::kWidth); return 1; }
SQInteger screen_height(HSQUIRRELVM v) { sq_pushinteger(v, Stage::kHeight); return 1; }

SQInteger random_i(HSQUIRRELVM v) { // RandomI(min, max): inclusive range
	SQInteger lo = sqb::arg_int(v, 2), hi = sqb::arg_int(v, 3);
	if (hi < lo) std::swap(lo, hi);
	sq_pushinteger(v, std::uniform_int_distribution<SQInteger>(lo, hi)(rng()));
	return 1;
}

SQInteger random_f(HSQUIRRELVM v) {
	float lo = sqb::arg_float(v, 2), hi = sqb::arg_float(v, 3);
	if (hi < lo) std::swap(lo, hi);
	sq_pushfloat(v, lo + (hi - lo) * std::uniform_real_distribution<float>(0.f, 1.f)(rng()));
	return 1;
}

std::string& save_root() {
	static std::string root = "save/";
	return root;
}
SQInteger get_save_root(HSQUIRRELVM v) { sq_pushstring(v, save_root().c_str(), -1); return 1; }
SQInteger set_save_root(HSQUIRRELVM v) { save_root() = sqb::arg_string(v, 2); return 0; }
SQInteger get_temp_root(HSQUIRRELVM v) { sq_pushstring(v, "temp/", -1); return 1; }

// SystemCall is used for title notes and support links. Never pass script
// commands, local paths or custom protocols to a shell or the OS URL handler.
bool is_web_url(std::string_view url) {
	const auto scheme = url.find("://");
	if (!((scheme == 4 && SDL_strncasecmp(url.data(), "http", 4) == 0) ||
		  (scheme == 5 && SDL_strncasecmp(url.data(), "https", 5) == 0))) return false;
	const auto rest = url.substr(scheme + 3);
	const auto authority = rest.substr(0, rest.find_first_of("/?#"));
	if (authority.empty() || authority.front() == ':' || authority.find('@') != std::string_view::npos) return false;
	const char* p = rest.data();
	size_t left = rest.size();
	while (left) {
		const auto ch = SDL_StepUTF8(&p, &left);
		if (ch <= 0x20 || ch == 0x7f || ch == '\\' || ch == '"' || ch == SDL_INVALID_UNICODE_CODEPOINT) return false;
	}
	return true;
}

SQInteger system_call(HSQUIRRELVM v) {
	const SQChar* url = nullptr;
	bool opened = false;
	if (sq_gettop(v) != 2 || SQ_FAILED(sq_getstring(v, 2, &url)) ||
		!is_web_url({url, static_cast<size_t>(sq_getsize(v, 2))})) {
		std::fprintf(stderr, "[SystemCall] rejected command or invalid web URL\n");
	} else if (!ScriptHost::current()->stage) {
		std::fprintf(stderr, "[SystemCall] web links disabled in headless mode\n");
	} else if (!(opened = SDL_OpenURL(url))) {
		std::fprintf(stderr, "[SystemCall] failed to open web URL: %s\n", SDL_GetError());
	}
	sq_pushinteger(v, opened ? 0 : -1);
	return 1;
}

SQInteger count_text_length(HSQUIRRELVM v) { // (text) -> {text = visible characters, ruby = furigana characters}
	size_t text = 0, ruby = 0;
	for (const TextRun& r : parse_text_markup(sqb::arg_string(v, 2))) {
		text += utf16_length(strip_controls(r.text));
		ruby += utf16_length(r.ruby);
	}
	sq_newtable(v);
	sq_pushstring(v, "text", -1);
	sq_pushinteger(v, static_cast<SQInteger>(text));
	sq_newslot(v, -3, SQFalse);
	sq_pushstring(v, "ruby", -1);
	sq_pushinteger(v, static_cast<SQInteger>(ruby));
	sq_newslot(v, -3, SQFalse);
	return 1;
}

SQInteger file_delete(HSQUIRRELVM v) {
	std::error_code ec;
	sq_pushinteger(v, std::filesystem::remove(sqb::arg_path(v, 2), ec) ? 0 : -1);
	return 1;
}
SQInteger file_copy(HSQUIRRELVM v) {
	std::error_code ec;
	std::filesystem::copy_file(sqb::arg_path(v, 2), sqb::arg_path(v, 3),
							   std::filesystem::copy_options::overwrite_existing, ec);
	sq_pushinteger(v, ec ? -1 : 0);
	return 1;
}
SQInteger file_move(HSQUIRRELVM v) {
	std::error_code ec;
	std::filesystem::rename(sqb::arg_path(v, 2), sqb::arg_path(v, 3), ec);
	sq_pushinteger(v, ec ? -1 : 0);
	return 1;
}

} // namespace

void register_global_natives(ScriptHost& h) {
	h.add_global("GetScreenWidth", screen_width);
	h.add_global("GetScreenHeight", screen_height);
	h.add_global("RandomI", random_i);
	h.add_global("RandomF", random_f);
	h.add_global("GetSavePathRoot", get_save_root);
	h.add_global("SetSavePathRoot", set_save_root);
	h.add_global("GetTempPathRoot", get_temp_root);
	h.add_global("SystemCall", system_call);
	h.add_global("OMW_Stack", [](HSQUIRRELVM v) -> SQInteger { // debugging aid: print the call stack of a script thread
		HSQUIRRELVM t = nullptr;
		if (SQ_FAILED(sq_getthread(v, 2, &t)) || !t) return 0;
		SQStackInfos si;
		for (SQInteger lvl = 0; SQ_SUCCEEDED(sq_stackinfos(t, lvl, &si)); lvl++)
			std::fprintf(stderr, "    at %s (%s:%d)\n", si.funcname ? si.funcname : "?", si.source ? si.source : "?", static_cast<int>(si.line));
		return 0;
	});
	h.add_global("OMW_TapKey", [](HSQUIRRELVM v) -> SQInteger { // debugging aid: a scripted key tap (DirectInput scancode)
		if (ScriptHost::current()->input) ScriptHost::current()->input->tap_key(static_cast<int>(sqb::arg_int(v, 2)));
		return 0;
	});
	// The script saves its route and calls g_App.exit() after this request.
	// Let it finish writing, then leave the next launch to the player.
	h.add_global("RebootRequest", [](HSQUIRRELVM) -> SQInteger {
		if (ScriptHost::current()->verbose) std::puts("[app] reboot requested; waiting for script exit");
		return 0;
	});
	h.add_global("CountTextLength", count_text_length);
	h.add_global("SetClearTrue", [](HSQUIRRELVM) -> SQInteger { return 0; }); // platform achievement hook (Steam); nothing to do here
	h.add_global("FileDelete", file_delete);
	h.add_global("FileCopy", file_copy);
	h.add_global("FileMove", file_move);
}

} // namespace omw
