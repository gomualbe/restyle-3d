#ifndef FABSTYLE_HLE_HID_HPP
#define FABSTYLE_HLE_HID_HPP

#include <cstdint>
#include <functional>
#include <memory>

namespace fab::hle {

// A single HID PAD report sample. `buttons` uses the fab::Btn bit layout
// (bit index == enum value in src/game/input.hpp):
//   bit 0  A,      bit 1  B,     bit 2  SELECT, bit 3  START
//   bit 4  RIGHT,  bit 5  LEFT,  bit 6  UP,     bit 7  DOWN
//   bit 8  R,      bit 9  L,     bit 10 X,      bit 11 Y
struct PadSnapshot {
    uint32_t buttons = 0;
    int16_t circle_x = 0;
    int16_t circle_y = 0;
};

// Installs the source of pad state polled by hid_update(). `fn` may be empty;
// an empty source yields a neutral (all-zero) pad.
void set_pad_source(std::function<PadSnapshot()> fn);

// Drives HID service timers/state for the given monotonic tick.
void hid_update(uint64_t tick);

// Registers "hid:USER" and "hid:SPVR" as the same service object.
void install_hid_service();

// Clears all pad/service state; intended for test isolation.
void hid_reset_for_tests();

}  // namespace fab::hle

#endif  // FABSTYLE_HLE_HID_HPP
