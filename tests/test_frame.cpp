#include "api/frame_history.h"
#include "game/texture.h"

#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #condition); return 1; } } while (false)

int main() {
	using namespace omw;
	Stage stage;
	auto a = stage.create("a");
	auto b = stage.create("b");
	auto c = stage.create("c");
	for (const auto& s : {a, b, c}) {
		s->kind = Sprite::Kind::Color;
		s->clickable = true;
		s->width = s->height = 100;
	}
	b->priority = c->priority = 2;
	stage.update_pointer(50, 50);
	CHECK(stage.hot() == c.get() && stage.is_hit(b.get()) && !stage.is_hit(a.get()));
	a->priority = 3;
	stage.update_pointer(50, 50);
	CHECK(stage.hot() == a.get() && !stage.is_hit(c.get()) && stage.was_hit(b.get()));
	stage.update_pointer(200, 200);
	CHECK(!stage.hot() && stage.was_hit(a.get()));

	FrameHistory history;
	DrawList list;
	stage.build_draw_list(list);
	CHECK(history.needs_draw(list, 1, true));
	history.presented(list, 1);
	for (int i = 0; i < 120; ++i) {
		stage.update(1000.f / 60);
		stage.build_draw_list(list);
		CHECK(!history.needs_draw(list, 1, true));
	}
	CHECK(history.needs_draw(list, 2, true)); // texture updated in place
	CHECK(!history.needs_draw(list, 1, false));
	CHECK(history.needs_draw(list, 1, true)); // restored
	history.presented(list, 1);
	a->move.value[0] = 20;
	stage.build_draw_list(list);
	CHECK(list.back().items.back().x[0] == 20 && history.needs_draw(list, 1, true));
	history.presented(list, 1);
	a->mask = b;
	stage.build_draw_list(list);
	CHECK(history.needs_draw(list, 1, true));
	history.presented(list, 1);
	b->move.value[0] = 5;
	stage.build_draw_list(list);
	CHECK(history.needs_draw(list, 1, true));
	a->fx.shade.value[0] = 1;
	stage.build_draw_list(list);
	CHECK(list.size() > 1);
	history.presented(list, 1);
	a->fx.shade.value[0] = 0.5f;
	stage.build_draw_list(list);
	CHECK(history.needs_draw(list, 1, true));

	Texture texture;
	a->fx.shade.value[0] = 0;
	a->texture = &texture;
	a->is_target = true;
	stage.build_draw_list(list);
	CHECK(list.size() == 2 && list.front().target == &texture && history.needs_draw(list, 1, false));
	history.presented(list, 1);
	stage.build_draw_list(list);
	CHECK(!history.needs_draw(list, 1, true)); // surface drawn before use
	b->surface = a;
	b->mask = a;
	stage.build_draw_list(list);
	history.presented(list, 1);
	stage.build_draw_list(list);
	CHECK(history.needs_draw(list, 1, true)); // feedback through the mask
	b->mask.reset();
	b->surface.reset();
	a->is_capture = true;
	stage.build_draw_list(list);
	CHECK(history.needs_draw(list, 1, false));
	history.presented(list, 1);
	stage.build_draw_list(list);
	CHECK(history.needs_draw(list, 1, true));
	a->is_target = a->is_capture = false;
	stage.build_draw_list(list);
	CHECK(list.size() == 1 && list.front().items.size() == 3);
	history.invalidate();
	CHECK(history.needs_draw(list, 1, true));
}
