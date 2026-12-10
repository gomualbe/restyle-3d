#include "game/screens.hpp"

#include <algorithm>
#include <cmath>

namespace fab {

ScreenRects layout_screens(ScreenLayout layout, int win_w, int win_h) {
    ScreenRects r;
    win_w = std::max(win_w, 1);
    win_h = std::max(win_h, 1);
    double s;
    if (layout == ScreenLayout::Vertical) {
        s = std::min(win_w / 400.0, win_h / 480.0);
        int tw = (int)(400 * s), th = (int)(240 * s);
        int bw = (int)(320 * s), bh = (int)(240 * s);
        int tx = std::max(0, (win_w - tw) / 2);
        int bx = std::max(0, (win_w - bw) / 2);
        int y = std::max(0, (win_h - th - bh) / 2);
        r.top = ScreenRect{tx, y, tw, th};
        r.bottom = ScreenRect{bx, y + th, bw, bh};
    } else if (layout == ScreenLayout::Side || layout == ScreenLayout::LargeSmall) {
        s = std::min(win_w / 720.0, win_h / 240.0);
        int tw = (int)(400 * s), th = (int)(240 * s);
        int bw = (int)(320 * s), bh = (int)(240 * s);
        int x = std::max(0, (win_w - tw - bw) / 2);
        int y = std::max(0, (win_h - th) / 2);
        r.top = ScreenRect{x, y, tw, th};
        r.bottom = ScreenRect{x + tw, y, bw, bh};
    } else {
        s = std::min(win_w / 400.0, win_h / 240.0);
        int tw = (int)(400 * s), th = (int)(240 * s);
        int x = std::max(0, (win_w - tw) / 2);
        int y = std::max(0, (win_h - th) / 2);
        r.top = ScreenRect{x, y, tw, th};
    }
    return r;
}

}  // namespace fab
