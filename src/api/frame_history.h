#pragma once

#include "game/stage.h"

#include <cstdint>
#include <unordered_set>

namespace omw {

// Compare by value, never by dereferencing old texture pointers.
class FrameHistory {
public:
	void invalidate() { valid_ = false; }

	bool needs_draw(const DrawList& list, uint64_t revision, bool visible) {
		if (visible) return !valid_ || revision != revision_ || list != previous_;
		invalidate(); // force a fresh presentation when the window returns
		for (const auto& pass : list) {
			if (pass.target) return true;
			for (const auto& item : pass.items)
				if (item.snap == DrawItem::Snap::Capture) return true;
		}
		return false;
	}

	void presented(DrawList& list, uint64_t revision) {
		valid_ = reusable(list);
		if (!valid_) return;
		previous_.swap(list);
		revision_ = revision;
	}

private:
	static bool reusable(const DrawList& list) {
		// Each pass clears its target. A surface is therefore reproducible unless
		// it is sampled before it has been drawn, reading the previous frame.
		std::unordered_set<Texture*> pending;
		for (const auto& pass : list)
			if (pass.target && !pending.insert(pass.target).second) return false;
		for (const auto& pass : list) {
			for (const auto& item : pass.items) {
				if (item.snap == DrawItem::Snap::Capture) return false;
				if (!pending.empty() && (pending.contains(item.texture) || pending.contains(item.trans_tex) ||
					pending.contains(item.mask.texture) || pending.contains(item.disp.texture))) return false;
			}
			if (pass.target) pending.erase(pass.target);
		}
		return true;
	}

	DrawList previous_;
	uint64_t revision_ = 0;
	bool valid_ = false;
};

} // namespace omw
