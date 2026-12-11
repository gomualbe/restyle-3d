#ifndef FABSTYLE_HLE_HID_HPP
#define FABSTYLE_HLE_HID_HPP

#include <cstdint>
#include <functional>
#include <memory>

namespace fab::hle {

// Pad snapshot: `buttons` uses the fab::Btn bit layout; the touch fields are in
// bottom-screen 320x240 coordinates.
struct PadSnapshot {
    uint32_t buttons = 0;
    int16_t circle_x = 0;
    int16_t circle_y = 0;
    bool touching = false;   // true while the bottom screen is touched
    uint16_t touch_x = 0;    // bottom-screen touch x, 0..319
    uint16_t touch_y = 0;    // bottom-screen touch y, 0..239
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
