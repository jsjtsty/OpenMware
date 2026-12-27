#include "game/stage.h"

#include "game/texture.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <set>

namespace omw {

void Sprite::Shake::start(float fx, float fy, float tx, float ty, float freq_ms, float time_ms, bool rnd) {
	from[0] = fx; from[1] = fy; to[0] = tx; to[1] = ty;
	freq = freq_ms > 0 ? freq_ms : 17.f;
	time = time_ms;
	timer = 0;
	random = rnd;
	active = time_ms > 0;
	off[0] = off[1] = 0;
	if (active) update(0);
}

void Sprite::Shake::update(float dt_ms) {
	if (!active) return;
	timer += dt_ms;
	if (timer >= time) {
		active = false;
		off[0] = off[1] = 0;
		return;
	}
	const float k = timer / time;
	const int step = static_cast<int>(timer / freq);
	for (int i = 0; i < 2; i++) {
		const float amp = from[i] + (to[i] - from[i]) * k;
		float sign = (step & 1) ? -1.f : 1.f;
		if (random) {
			seed = seed * 1664525u + 1013904223u + static_cast<uint32_t>(step) * 2654435761u + i;
			sign = static_cast<float>((seed >> 8) & 0xFFFF) / 32767.5f - 1.f;
		}
		off[i] = amp * sign;
	}
}

Sprite::Sprite() {
	for (auto& c : color) c.set({255.f, 255.f, 255.f});
}

void Sprite::BezierPath::apply(float u_now, Anim<3>& move) const {
	const size_t segments = pts.size() / 4;
	if (segments == 0) return;
	const float s = std::clamp(u_now, 0.f, 1.f) * static_cast<float>(segments);
	const size_t seg = std::min(static_cast<size_t>(s), segments - 1);
	const float t = s - static_cast<float>(seg), k = 1.f - t;
	const float b0 = k * k * k, b1 = 3 * k * k * t, b2 = 3 * k * t * t, b3 = t * t * t;
	for (int i = 0; i < 3; i++)
		move.value[i] = origin[i] + b0 * pts[seg * 4][i] + b1 * pts[seg * 4 + 1][i] + b2 * pts[seg * 4 + 2][i] + b3 * pts[seg * 4 + 3][i];
}

void Sprite::update(float dt_ms) {
	const float dt = dt_ms * time_scale;
	if (tick) tick(dt);
	move.update(dt);
	if (bezier.on) {
		bezier.u.update(dt);
		bezier.apply(bezier.u.value[0], move);
		if (!bezier.u.active) bezier.on = false;
	}
	scale.update(dt);
	rotate.update(dt);
	fade.update(dt);
	scroll.update(dt);
	shake.update(dt);
	trans.update(dt);
	for (auto& c : color) c.update(dt);
	fx.update(dt);
	if (blur.on) {
		blur.hist.push_back({{move.value[0], move.value[1], move.value[2]}, {rotate.value[0], rotate.value[1], rotate.value[2]}, {scale.value[0], scale.value[1]}});
		const size_t cap = static_cast<size_t>((blur.count + 1) * blur.latency * 0.06f);
		while (blur.hist.size() > cap && blur.hist.size() > 1) blur.hist.erase(blur.hist.begin());
	}
}

std::shared_ptr<Sprite> Stage::create(const std::string& name) {
	auto s = std::make_shared<Sprite>();
	s->name = name;
	s->order = next_order_++;
	sprites_.push_back(s);
	return s;
}

void Stage::remove(const Sprite* s) {
	sprites_.erase(std::remove_if(sprites_.begin(), sprites_.end(), [s](const auto& p) { return p.get() == s; }), sprites_.end());
}

void Stage::update(float dt_ms) {
	for (auto& s : sprites_) s->update(dt_ms);
	// Sprites the script no longer holds disappear from the stage.
	sprites_.erase(std::remove_if(sprites_.begin(), sprites_.end(), [](const auto& p) { return p->released; }), sprites_.end());
}

namespace {
DrawQuad make_quad(const Sprite* s, const Sprite::Pose* pose = nullptr) {
	if (s->prepare_texture) s->prepare_texture();
	DrawQuad d;
	d.texture = s->texture;
	d.a = s->fade.value[0];
	const float w = s->width, h = s->height;
	const float px = w * 0.5f + s->pivot_x, py = h * 0.5f + s->pivot_y;
	const float mx = pose ? pose->move[0] : s->move.value[0], my = pose ? pose->move[1] : s->move.value[1];
	const float rz = pose ? pose->rotate[2] : s->rotate.value[2];
	const float sx = pose ? pose->scale[0] : s->scale.value[0], sy = pose ? pose->scale[1] : s->scale.value[1];
	const float cs = std::cos(rz), sn = std::sin(rz);
	const float lx[4] = {0, w, w, 0}, ly[4] = {0, 0, h, h};
	for (int i = 0; i < 4; i++) {
		const float dx = (lx[i] - px) * sx, dy = (ly[i] - py) * sy;
		d.x[i] = mx + s->shake.off[0] + px + dx * cs - dy * sn;
		d.y[i] = my + s->shake.off[1] + py + dx * sn + dy * cs;
		d.r[i] = s->color[i].value[0] / 255.f;
		d.g[i] = s->color[i].value[1] / 255.f;
		d.b[i] = s->color[i].value[2] / 255.f;
	}
	// Links transform child coordinates around the parent's local pivot. The game
	// uses zero-size parents to pan and zoom before projecting each layer at its Z.
	for (auto p = s->parent.lock(); p && !p->released; p = p->parent.lock()) {
		const float x = p->width * 0.5f + p->pivot_x, y = p->height * 0.5f + p->pivot_y;
		const float c = std::cos(p->rotate.value[2]), snp = std::sin(p->rotate.value[2]);
		for (int i = 0; i < 4; ++i) {
			const float dx = (d.x[i] - x) * p->scale.value[0], dy = (d.y[i] - y) * p->scale.value[1];
			d.x[i] = p->move.value[0] + p->shake.off[0] + x + dx * c - dy * snp;
			d.y[i] = p->move.value[1] + p->shake.off[1] + y + dx * snp + dy * c;
		}
	}
	if (auto cam = s->camera.lock(); cam && !cam->released && cam->camera_fov > 0 && cam->camera_fov < 180) {
		const float depth = (pose ? pose->move[2] : s->move.value[2]) - cam->move.value[2];
		if (depth < cam->near_clip || depth > cam->far_clip || depth <= 0) {
			DrawQuad clipped{};
			clipped.a = 0;
			return clipped;
		}
		const float cx = Stage::kWidth * 0.5f, cy = Stage::kHeight * 0.5f;
		const float half_fov = cam->camera_fov * (3.14159265f / 360.f);
		const float factor = cy / (std::tan(half_fov) * depth);
		const float aspect_scale = cam->camera_aspect > 0 ? (cx / cy) / cam->camera_aspect : 1.f;
		for (int i = 0; i < 4; ++i) {
			d.x[i] = cx + (d.x[i] - cx - cam->move.value[0]) * factor * aspect_scale;
			d.y[i] = cy + (d.y[i] - cy - cam->move.value[1]) * factor;
		}
	}
	float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
	if (s->texture && s->kind == Sprite::Kind::Image) {
		const float tw = static_cast<float>(s->texture->w), th = static_cast<float>(s->texture->h);
		const float sw = s->sub_w > 0 ? static_cast<float>(s->sub_w) : tw, sh = s->sub_h > 0 ? static_cast<float>(s->sub_h) : th;
		u0 = s->sub_x / tw;
		v0 = s->sub_y / th;
		u1 = (s->sub_x + sw) / tw;
		v1 = (s->sub_y + sh) / th;
	}
	u0 += s->scroll.value[0];
	u1 += s->scroll.value[0];
	v0 += s->scroll.value[1];
	v1 += s->scroll.value[1];
	d.u[0] = u0; d.v[0] = v0;
	d.u[1] = u1; d.v[1] = v0;
	d.u[2] = u1; d.v[2] = v1;
	d.u[3] = u0; d.v[3] = v1;
	return d;
}

DrawItem make_item(const Sprite* s, const Sprite::Pose* pose = nullptr) {
	DrawItem d;
	static_cast<DrawQuad&>(d) = make_quad(s, pose);
	d.blend = s->blend;
	if (s->kind == Sprite::Kind::Screen) {
		d.snap = DrawItem::Snap::Screen;
		d.rx = static_cast<float>(s->sub_x);
		d.ry = static_cast<float>(s->sub_y);
		d.rw = s->sub_w > 0 ? static_cast<float>(s->sub_w) : s->width;
		d.rh = s->sub_h > 0 ? static_cast<float>(s->sub_h) : s->height;
	} else if (s->is_capture && s->capturing) {
		if (s->freeze_after_draw && s->texture && s->texture->copies > 0) { // stopped and a picture has been taken: freeze now
			s->freeze_after_draw = false;
			const_cast<Sprite*>(s)->capturing = false;
		} else {
			d.snap = DrawItem::Snap::Capture;
			s->drawn_capturing = true;
		}
	}
	d.premult = s->is_target && !s->is_capture;
	if (const auto m = s->mask.lock(); m && m->kind != Sprite::Kind::None) {
		d.has_mask = true;
		d.mask = make_quad(m.get());
	}
	if (const auto m = s->displacement.lock(); m && (m->texture || m->prepare_texture)) {
		d.disp = make_quad(m.get());
		d.has_disp = d.disp.texture != nullptr;
	}
	if (s->trans_on && s->trans_tex) {
		d.trans_tex = s->trans_tex;
		d.trans_now = std::clamp(s->trans.value[0], 0.f, 1.f);
		d.trans_rate = s->trans_rate;
	}
	return d;
}
} // namespace

std::shared_ptr<Sprite> Stage::find(const std::string& name) const {
	for (auto it = sprites_.rbegin(); it != sprites_.rend(); ++it)
		if ((*it)->name == name && !(*it)->released) return *it;
	return nullptr;
}

void Stage::build_draw_list(DrawList& out) const {
	std::vector<const Sprite*> order;
	order.reserve(sprites_.size());
	bool flat = true;
	for (const auto& s : sprites_) {
		if (s->kind == Sprite::Kind::None || s->is_mask || s->released || s->erase || !(s->fade.value[0] > 0.f)) continue;
		order.push_back(s.get());
		if (s->is_target || !s->surface.expired() || s->fx.any() || s->blur.on) flat = false;
	}
	// Creation order is unique, so equal priorities need no stable sort buffer.
	std::sort(order.begin(), order.end(), [](const Sprite* a, const Sprite* b) {
		return a->priority != b->priority ? a->priority < b->priority : a->order < b->order;
	});

	// The usual single screen pass needs neither surface buckets nor intermediate copies.
	if (flat) {
		if (out.size() != 1 || out.front().op != RenderPass::Op::Draw || out.front().target || out.front().temp_target >= 0) {
			out.clear();
			out.emplace_back();
		}
		auto& pass = out.front();
		pass.hi = true;
		pass.w = kWidth;
		pass.h = kHeight;
		pass.items.clear();
		pass.items.reserve(order.size());
		for (const Sprite* s : order) pass.items.push_back(make_item(s));
		return;
	}
	out.clear();
	// Sprites per surface (null: the game frame), then the passes with the surfaces a surface contains first.
	struct Entry {
		const Sprite* s;
		DrawItem item;
		std::vector<RenderPass> pre; // effect chain that has to run before the pass this item is drawn in
	};
	std::map<const Sprite*, std::vector<Entry>> buckets;
	int next_temp = 0;
	for (const Sprite* s : order) {
		const auto t = s->surface.lock();
		const Sprite* target = t && t->is_target && !t->released && t.get() != s && t->texture ? t.get() : nullptr;
		const int w = target ? target->texture->w : kWidth, h = target ? target->texture->h : kHeight;
		Entry e{s, make_item(s), {}};
		if (s->fx.any() && e.item.snap == DrawItem::Snap::None) {
			// Draw the sprite alone into a temporary texture, run the effects over it, then composite the result.
			const int a = next_temp++, b = next_temp++;
			int cur = a;
			RenderPass draw;
			draw.temp_target = a;
			draw.hi = !target;
			draw.w = w;
			draw.h = h;
			DrawItem single = e.item;
			single.blend = BLEND_NORMAL;
			single.a = 1.f;
			draw.items.push_back(single);
			e.pre.push_back(std::move(draw));
			auto effect = [&](RenderPass::Op op, int in, int dst) {
				RenderPass p;
				p.op = op;
				p.in_temp = in;
				p.hi = !target;
				p.temp_target = dst;
				p.w = w;
				p.h = h;
				return p;
			};
			if (const float shade = s->fx.shade.value[0]; shade > 0.f) {
				const float sigma = shade * (10.f + 8.f * static_cast<float>(s->fx.shade_level));
				RenderPass bx = effect(RenderPass::Op::Blur, cur, b);
				bx.p[0] = 1.f / static_cast<float>(w);
				bx.p[2] = sigma;
				RenderPass by = effect(RenderPass::Op::Blur, b, cur);
				by.p[1] = 1.f / static_cast<float>(h);
				by.p[2] = sigma;
				e.pre.push_back(std::move(bx));
				e.pre.push_back(std::move(by));
			}
			if (s->fx.any_warp()) {
					// bounding box of the sprite in the temporary texture (uv); centres are given in sprite pixels
					float bx0 = e.item.x[0], bx1 = bx0, by0 = e.item.y[0], by1 = by0;
					for (int i = 1; i < 4; i++) {
						bx0 = std::min(bx0, e.item.x[i]);
						bx1 = std::max(bx1, e.item.x[i]);
						by0 = std::min(by0, e.item.y[i]);
						by1 = std::max(by1, e.item.y[i]);
					}
					const float fw = static_cast<float>(w), fh = static_cast<float>(h);
					const float sw = std::max(1.f, s->width), sh = std::max(1.f, s->height);
					auto warp = [&](int kind, float cx, float cy, float power, float freq, float phase, float extra) {
						RenderPass p = effect(RenderPass::Op::Warp, cur, cur == a ? b : a);
						p.p[0] = static_cast<float>(kind);
						p.p[1] = (bx0 + cx / sw * (bx1 - bx0)) / fw;
						p.p[2] = (by0 + cy / sh * (by1 - by0)) / fh;
						p.p[3] = fw / fh;
						p.p[4] = power;
						p.p[5] = freq;
						p.p[6] = phase;
						p.p[7] = extra;
						p.p[8] = sw;
						p.p[9] = sh;
						p.p[12] = bx0 / fw;
						p.p[13] = by0 / fh;
						p.p[14] = bx1 / fw;
						p.p[15] = by1 / fh;
						cur = p.temp_target;
						e.pre.push_back(std::move(p));
					};
					const auto& fx = s->fx;
					if (fx.lens.value[0] != 0) warp(1, fx.lens_cx, fx.lens_cy, fx.lens.value[0], 0.f, 0.f, fx.lens.value[1]);
					if (fx.ripple.value[0] != 0) warp(0, fx.ripple_cx, fx.ripple_cy, fx.ripple.value[0], fx.ripple.value[1], fx.ripple_phase, 0.f);
					if (fx.raster.value[0] != 0) warp(2, 0.f, 0.f, fx.raster.value[0], fx.raster.value[1], fx.raster_phase, fx.raster_rotate * 0.017453292f);
				}
				if (s->fx.any_color()) {
				RenderPass c = effect(RenderPass::Op::Color, cur, cur == a ? b : a);
				c.p[0] = s->fx.hue.value[0];
				c.p[1] = s->fx.saturation.value[0];
				c.p[2] = s->fx.brightness.value[0];
				c.p[3] = s->fx.glow.value[0];
				c.p[4] = s->fx.sepia.value[0];
				c.p[5] = s->fx.nega.value[0];
				c.p[6] = s->fx.mono.value[0];
				c.p[8] = s->fx.mono_cb;
				c.p[9] = s->fx.mono_cr;
				cur = c.temp_target;
				e.pre.push_back(std::move(c));
			}
			DrawItem comp;
			comp.x[0] = comp.x[3] = comp.y[0] = comp.y[1] = 0.f;
			comp.x[1] = comp.x[2] = static_cast<float>(w);
			comp.y[2] = comp.y[3] = static_cast<float>(h);
			comp.u[0] = comp.u[3] = comp.v[0] = comp.v[1] = 0.f;
			comp.u[1] = comp.u[2] = comp.v[2] = comp.v[3] = 1.f;
			for (int i = 0; i < 4; i++) comp.r[i] = comp.g[i] = comp.b[i] = 1.f;
			comp.a = e.item.a;
			comp.blend = s->blend;
			comp.premult = true;
			comp.temp = cur;
			e.item = comp;
		}
		// Afterimages: ghosts at earlier poses of the sprite, oldest first (index i = 0 is the oldest).
		std::vector<Entry> ghosts;
		if (s->blur.on && !s->blur.hist.empty() && e.item.snap == DrawItem::Snap::None) {
			const auto& b = s->blur;
			const int n = b.count;
			auto same = [](const Sprite::Pose& p, const Sprite::Pose& q) {
				for (int k = 0; k < 3; k++)
					if (static_cast<int>(p.move[k]) != static_cast<int>(q.move[k]) || static_cast<int>(p.rotate[k] * 1000.f) != static_cast<int>(q.rotate[k] * 1000.f)) return false;
				return static_cast<int>(p.scale[0] * 1000.f) == static_cast<int>(q.scale[0] * 1000.f) && static_cast<int>(p.scale[1] * 1000.f) == static_cast<int>(q.scale[1] * 1000.f);
			};
			std::vector<Sprite::Pose> poses;
			for (int i = 0; i < n; i++) {
				const size_t lag = static_cast<size_t>((n - i) * b.latency * 0.06f);
				poses.push_back(lag < b.hist.size() ? b.hist[b.hist.size() - lag - 1] : b.hist.front());
			}
			const Sprite::Pose current = b.hist.back();
			for (int i = 0; i < n; i++) {
				const Sprite::Pose& next = b.mode == 1 || i == n - 1 ? current : poses[static_cast<size_t>(i) + 1];
				if (same(poses[static_cast<size_t>(i)], next)) continue;
				Entry g{s, make_item(s, &poses[static_cast<size_t>(i)]), {}};
				g.item.a = e.item.a * b.alpha;
				ghosts.push_back(std::move(g));
			}
		}
		auto& bucket = buckets[target];
		if (s->blur.back) {
			for (auto& g : ghosts) bucket.push_back(std::move(g));
			bucket.push_back(std::move(e));
		} else {
			bucket.push_back(std::move(e));
			for (auto it = ghosts.rbegin(); it != ghosts.rend(); ++it) bucket.push_back(std::move(*it));
		}
	}
	std::set<const Sprite*> emitted;
	std::function<void(const Sprite*, int)> emit = [&](const Sprite* target, int depth) {
		if (!emitted.insert(target).second || depth > 16) return;
		auto& list = buckets[target];
		for (const auto& e : list)
			if (e.s->is_target && !e.s->is_capture) emit(e.s, depth + 1);
		for (auto& e : list)
			for (auto& p : e.pre) out.push_back(std::move(p));
		RenderPass pass;
		pass.hi = !target;
		if (target) {
			pass.target = target->texture;
			pass.w = target->texture->w;
			pass.h = target->texture->h;
		} else {
			pass.w = kWidth;
			pass.h = kHeight;
		}
		pass.items.reserve(list.size());
		for (auto& e : list) pass.items.push_back(std::move(e.item));
		out.push_back(std::move(pass));
	};
	emit(nullptr, 0); // surfaces whose own parent is invisible are not reached, and so not drawn
}

namespace {
bool sprite_hit(const Sprite& s, float x, float y) {
	if (s.width <= 0 || s.height <= 0 || s.scale.value[0] == 0 || s.scale.value[1] == 0) return false;
	// Invert the rendered quad so linked and projected controls follow the image.
	const auto q = make_quad(&s);
	const float ax = q.x[1] - q.x[0], ay = q.y[1] - q.y[0];
	const float bx = q.x[3] - q.x[0], by = q.y[3] - q.y[0];
	const float det = ax * by - ay * bx;
	if (det == 0) return false;
	const float dx = x - q.x[0], dy = y - q.y[0];
	const float lx = (dx * by - dy * bx) / det * s.width;
	const float ly = (dy * ax - dx * ay) / det * s.height;
	if (lx < 0 || ly < 0 || lx >= s.width || ly >= s.height) return false;
	if (s.check_alpha && s.texture && !s.texture->alpha.empty()) {
		const float sw = s.sub_w > 0 ? static_cast<float>(s.sub_w) : static_cast<float>(s.texture->w - s.sub_x);
		const float sh = s.sub_h > 0 ? static_cast<float>(s.sub_h) : static_cast<float>(s.texture->h - s.sub_y);
		const int tx = std::clamp(s.sub_x + static_cast<int>(lx * sw / s.width), 0, s.texture->w - 1);
		const int ty = std::clamp(s.sub_y + static_cast<int>(ly * sh / s.height), 0, s.texture->h - 1);
		return s.texture->alpha[static_cast<size_t>(ty) * s.texture->w + tx] > 0;
	}
	return true;
}
} // namespace

void Stage::update_pointer(float x, float y) {
	prev_hot_ = hot_;
	hot_ = nullptr;
	prev_hits_.swap(hits_);
	hits_.clear();
	for (const auto& sp : sprites_) {
		const Sprite* s = sp.get();
		if (!s->clickable || s->released || (hot_ && s->priority < hot_->priority) || !sprite_hit(*s, x, y)) continue;
		if (!hot_ || s->priority > hot_->priority) hits_.clear();
		hits_.push_back(s);
		if (hits_.size() == 1 || s->order > hot_->order) hot_ = s;
	}
}

void Stage::dump() const {
	for (const auto& s : sprites_)
		std::printf("  sprite %-28s kind=%d prio=%d fade=%.2f pos=(%.0f,%.0f) size=%.0fx%.0f scale=(%.2f,%.2f) tex=%d erase=%d trans=%.2f/%d fadeanim=%d moveanim=%d\n", s->name.c_str(),
					static_cast<int>(s->kind), s->priority, s->fade.value[0], s->move.value[0], s->move.value[1], s->width, s->height,
					s->scale.value[0], s->scale.value[1], s->texture ? 1 : 0, s->erase ? 1 : 0, s->trans.value[0], s->trans.active ? 1 : 0, s->fade.active ? 1 : 0,
					s->move.active ? 1 : 0);
}

} // namespace omw
