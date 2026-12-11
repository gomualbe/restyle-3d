#pragma once

#include "game/input.hpp"
#include "platform/config.hpp"

namespace fab {

// Plain-text button name for the Controls tab. Keyboard shows the default key for the button,
// Xbox and PlayStation show their face-button names, Generic shows the 3DS letter names.
// Positional maps 3DS positions onto the controller face (A = right, B = bottom, X = top, Y = left).
// ByName keeps the 3DS letter names. Returns a string literal, never null.
const char* glyph_for(Btn b, Device d, ButtonLayout layout);

}  // namespace fab
