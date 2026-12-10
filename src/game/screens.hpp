#pragma once

#include "platform/config.hpp"

namespace fab {

struct ScreenRect {
    int x = 0, y = 0, w = 0, h = 0;
};

struct ScreenRects {
    ScreenRect top;
    ScreenRect bottom;  // zero rect when the layout is top_only
};

// large_small is laid out like side for now; the screen sizes do not differ yet (TODO).
// Integer rects for the DS-style screens inside a win_w x win_h area. Top is 400x240 units and
// bottom 320x240 units; aspect is kept and the two never overlap. Sizes are clamped to >= 1.
ScreenRects layout_screens(ScreenLayout layout, int win_w, int win_h);

}  // namespace fab
