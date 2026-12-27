// The 2D stage: every live sprite of the script world, its animated properties, and the draw list for a frame.
#pragma once

#include <algorithm>

#include "game/anim.h"
#include "render/blend.h"

#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace omw {

struct Texture;

struct Sprite {
	enum class Kind { None, Image, Color, Screen };

	std::string name;
	Kind kind = Kind::None;
	int priority = 0;
	bool erase = false;    // SetErase(true): the sprite is hidden (not drawn); it still exists
	bool released = false; // the script dropped its last reference: the sprite leaves the stage
	float time_scale = 1.f;
	int blend = BLEND_NORMAL;
	uint64_t order = 0; // creation order, tie-break for equal priorities

	// source
	std::string file;
	Texture* texture = nullptr;
	std::shared_ptr<Texture> texture_hold; // keeps a cached picture alive while this sprite shows it (null for surfaces)
	int sub_x = 0, sub_y = 0, sub_w = -1, sub_h = -1; // sub-rectangle of the image (-1: whole)
	float width = 0, height = 0;

	// animated properties
	Anim<3> move{0.f};
	Anim<2> scale{1.f};
	Anim<3> rotate{0.f};
	Anim<1> fade{1.f};
	float color_factor = 1.f; // script RGB to stage RGB
	std::array<Anim<3>, 4> color; // per-corner RGB (0..255)
	Anim<2> scroll{0.f};
	// Shake: an offset that flips sign every `freq` ms (random: a new random offset), its amplitude going from `from` to `to` over `time`.
	struct Shake {
		bool active = false, random = false;
		float from[2] = {0, 0}, to[2] = {0, 0};
		float freq = 17, time = 0, timer = 0;
		float off[2] = {0, 0};
		uint32_t seed = 1;
		void start(float fx, float fy, float tx, float ty, float freq_ms, float time_ms, bool rnd);
		void update(float dt_ms);
	} shake;
	bool is_mask = false;   // SQSpriteMask: never drawn itself, only as the mask of other sprites
	std::weak_ptr<Sprite> mask;           // SetMask: sprite whose picture multiplies this one (screen space)
	std::weak_ptr<Sprite> displacement;   // SetDisplacementMap
	// Transition (SQSprite.transition): the sprite shows through a rule image; `trans` runs 0..1 (invisible..visible)
	bool trans_on = false;
	Anim<1> trans{0.f};
	float trans_rate = 0.3f;
	std::string trans_file;
	Texture* trans_tex = nullptr;
	std::shared_ptr<Texture> trans_hold;
	bool clickable = false, check_alpha = false; // SetClickable: takes part in mouse hit testing
	// SQSpriteRenderTarget: `texture` is an offscreen surface (w x h) that the sprites assigned to it are drawn into;
	// a capture target instead copies what has been drawn below it (shake / filter sprites), while `capturing`.
	bool is_target = false, is_capture = false, capturing = true;
	// stop() on a capture that has not been drawn yet: take the picture in the next frame, then freeze.
	mutable bool freeze_after_draw = false, drawn_capturing = false;
	std::weak_ptr<Sprite> surface; // SetSurface: the target this sprite is drawn into (none: the screen)

	// Post effects of the sprite's picture (values as the scripts give them after their /1000 scaling).
	struct Effects {
		Anim<1> hue, saturation, brightness, glow; // pshsv: hue shift 0..1, saturation/brightness added, glow added to the value
		Anim<1> sepia, nega, mono;                 // 0..1 mixes
		Anim<1> shade;                             // "shading": soft-focus blur strength 0..1 (guess, see docs/render-notes.md)
		float mono_cb = 0, mono_cr = 0;
		int shade_level = 0;                       // SHADE_LEVEL_LOW/MIDDLE/HIGH = 0/2/4
		float shade_density = 0;
		bool any_color() const {
			return hue.value[0] != 0 || saturation.value[0] != 0 || brightness.value[0] != 0 || glow.value[0] != 0 || sepia.value[0] > 0 ||
				   nega.value[0] > 0 || mono.value[0] > 0;
		}
		// Distortions: ripple / raster = {power, frequency, speed}, lens = {power, radius}. Centres are in sprite pixels, the
		// raster angle in degrees, the phases (advanced by the speed) in radians. Exact scaling of the originals is a guess.
		Anim<3> ripple, raster;
		Anim<2> lens;
		float ripple_cx = 0, ripple_cy = 0, lens_cx = 0, lens_cy = 0, raster_rotate = 0;
		float ripple_phase = 0, raster_phase = 0;
		bool any_warp() const { return ripple.value[0] != 0 || raster.value[0] != 0 || lens.value[0] != 0; }
		bool any() const { return any_color() || shade.value[0] > 0 || any_warp(); }
		void update(float dt) {
			for (Anim<1>* a : {&hue, &saturation, &brightness, &glow, &sepia, &nega, &mono, &shade}) a->update(dt);
			ripple.update(dt);
			raster.update(dt);
			lens.update(dt);
			constexpr float kTau = 6.2831853f;
			if (ripple.value[2] != 0 || std::abs(ripple_phase) >= kTau)
				ripple_phase = std::fmod(ripple_phase + ripple.value[2] * dt * 0.001f * kTau, kTau);
			if (raster.value[2] != 0 || std::abs(raster_phase) >= kTau)
				raster_phase = std::fmod(raster_phase + raster.value[2] * dt * 0.001f * kTau, kTau);
		}
	} fx;
	// SetBlur (afterimages, Diesel::CEffectBlur): the transform of every frame is recorded; `count` ghosts are drawn at the
	// poses of (count - i) * latency ms ago (60 frames/s), i = 0..count-1, each with alpha * the sprite's own alpha. A ghost equal
	// to the next one (mode 0) or to the current pose (mode 1) is skipped. back: ghosts go behind the sprite, else on top.
	struct Pose {
		float move[3], rotate[3], scale[2];
	};
	struct Blur {
		bool on = false, back = false;
		int count = 1, latency = 16, mode = 0;
		float alpha = 0;
		std::vector<Pose> hist; // oldest first, the last entry is the current frame
	} blur;
	// SetBezier/BeginBezier: the sprite follows chained cubic curves through the control points (groups of four: start, two
	// handles, end), given as offsets from where it was when the move began; `u` runs 0..1 over the move time with the tempo.
	struct BezierPath {
		std::vector<std::array<float, 3>> pts;
		std::array<float, 3> origin{};
		Anim<1> u;
		bool on = false;
		void apply(float u_now, Anim<3>& move) const;
	} bezier;
	float pivot_x = 0, pivot_y = 0; // pixel offsets from centre, also valid for zero-size transform nodes
	std::weak_ptr<Sprite> parent, camera;
	float camera_fov = 0; // vertical degrees on a perspective camera node
	float camera_aspect = 0;
	float near_clip = 1, far_clip = 100000;

	std::function<void(float dt_ms)> tick; // optional per-frame hook (text typing)
	std::function<void()> prepare_texture; // lazily materialize pixels for a draw or mask

	Sprite();
	void update(float dt_ms);
};

// One quad of the frame, in virtual 1024x576 pixel coordinates before projection.
struct DrawQuad {
	bool operator==(const DrawQuad&) const = default;
	Texture* texture = nullptr;
	float x[4], y[4];       // corner positions in game pixels (TL, TR, BR, BL)
	float u[4], v[4];       // texture coordinates
	float r[4], g[4], b[4]; // corner colours 0..1
	float a = 1.f;
};

struct DrawItem : DrawQuad {
	bool operator==(const DrawItem&) const = default;
	int blend = BLEND_NORMAL;
	// mask / displacement sprites are drawn into screen-space helper textures; transition rule image + progress
	bool has_mask = false, has_disp = false;
	DrawQuad mask{}, disp{};
	Texture* trans_tex = nullptr; // null: no transition
	float trans_now = 0.f, trans_rate = 0.3f;
	// Snapshots of the pass target drawn so far: Screen sprites show the region (rx, ry, rw, rh) of it; capture sprites first
	// copy it into their own texture.
	enum class Snap { None, Screen, Capture } snap = Snap::None;
	float rx = 0, ry = 0, rw = 0, rh = 0;
	bool premult = false; // the texture is an offscreen surface (premultiplied alpha)
	int temp = -1;        // >= 0: the picture is the renderer's temporary texture of that slot (result of an effect chain)
};

// One render pass. Draw: the items drawn into `target` (null: the game frame) or temporary slot `temp_target`, in order.
// Blur/Color: a post effect of temporary slot `in_temp` written to `temp_target`.
struct RenderPass {
	bool operator==(const RenderPass&) const = default;
	enum class Op { Draw, Blur, Color, Warp } op = Op::Draw;
	Texture* target = nullptr;
	int temp_target = -1;
	int in_temp = -1;
	int w = 0, h = 0;
	bool hi = false; // part of the game frame: rendered at the renderer's supersampled resolution
	std::vector<DrawItem> items;
	// Blur: p[0..1] = step in UV, p[2] = sigma in texels.  Color: p[0..3] hue/saturation/value/glow, p[4..6] sepia/nega/mono,
	// p[8..9] mono cb/cr.  Warp: p[0] kind (0 ripple, 1 lens, 2 raster), p[1..2] centre (uv), p[3] aspect (sprite w/h),
	// p[4..7] power, frequency, phase, radius (lens) / angle (raster), p[8..9] sprite size in px, p[12..15] sprite uv bounds.
	float p[16] = {};
};
using DrawList = std::vector<RenderPass>; // surfaces first, the game frame last

class Stage {
public:
	// The size of the game's screen in pixels: 1024x576 unless the game's setting.ini says otherwise (set once, before the window opens).
	static inline int kWidth = 1024, kHeight = 576;

	std::shared_ptr<Sprite> create(const std::string& name);
	void remove(const Sprite* s);
	std::shared_ptr<Sprite> find(const std::string& name) const; // most recent sprite with that name
	void update(float dt_ms);
	// Visible sprites back-to-front as quads, grouped into the passes of their surfaces.
	void build_draw_list(DrawList& out) const;
	// Finds the clickable sprite under the cursor (topmost wins); call once per frame before the script runs.
	void update_pointer(float x, float y);
	const Sprite* hot() const { return hot_; }
	const Sprite* previous_hot() const { return prev_hot_; }
	// Every clickable sprite under the cursor at the top priority counts as hit: overlapping buttons of equal priority (a
	// popup menu over a save slot) both see the cursor, and the scripts decide which one is active.
	bool is_hit(const Sprite* s) const { return s && std::find(hits_.begin(), hits_.end(), s) != hits_.end(); }
	bool was_hit(const Sprite* s) const { return s && std::find(prev_hits_.begin(), prev_hits_.end(), s) != prev_hits_.end(); }
	size_t size() const { return sprites_.size(); }
	void dump() const; // one line per sprite on stdout (debugging)

private:
	std::vector<std::shared_ptr<Sprite>> sprites_;
	uint64_t next_order_ = 0;
	const Sprite* hot_ = nullptr;
	const Sprite* prev_hot_ = nullptr;
	std::vector<const Sprite*> hits_, prev_hits_;
};

} // namespace omw
