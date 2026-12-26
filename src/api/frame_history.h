#pragma once

#include "game/stage.h"

#include <cstdint>

namespace omw {

// Only a successfully presented, side-effect-free frame can be reused. The
// previous list is compared by value, never by dereferencing old texture pointers.
class FrameHistory {
public:
	void invalidate() { valid_ = false; }

	bool needs_draw(const DrawList& list, uint64_t revision, bool visible) {
		if (!visible) invalidate();
		for (const auto& pass : list) {
			// Script-owned surfaces and captures can feed subsequent frames.
			if (pass.target) return true;
			for (const auto& item : pass.items)
				if (item.snap == DrawItem::Snap::Capture) return true;
		}
		return visible && (!valid_ || revision != revision_ || list != previous_);
	}

	void presented(DrawList& list, uint64_t revision) {
		previous_.swap(list);
		revision_ = revision;
		valid_ = true;
	}

private:
	DrawList previous_;
	uint64_t revision_ = 0;
	bool valid_ = false;
};

} // namespace omw
