#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "game/screens.hpp"
#include "hle/hid.hpp"
#include "platform/config.hpp"

namespace fab {

// 3DS HID PAD order: bit index == enum value.
enum class Btn { A, B, Select, Start, Right, Left, Up, Down, R, L, X, Y };

constexpr int hid_bit(Btn b) { return static_cast<int>(b); }

struct InputState {
    uint32_t buttons = 0;
    int16_t circle_x = 0, circle_y = 0;  // -156..156, up is positive
    bool touch = false;
    uint16_t touch_x = 0, touch_y = 0;   // 0..319, 0..239
};

enum class Device { Keyboard, Xbox, PlayStation, Generic };

// Controller facts the mapper needs. Injected so tests run without hardware.
struct PadInfo {
    SDL_GamepadType type = SDL_GAMEPAD_TYPE_UNKNOWN;
    std::function<SDL_GamepadButtonLabel(SDL_GamepadButton)> label;  // may be empty
};
using PadInfoFn = std::function<PadInfo(SDL_JoystickID)>;

class InputMapper {
public:
    InputMapper();
    explicit InputMapper(const InputConfig& cfg);

    // Empty maps in cfg fall back to the defaults; invalid names are ignored (default kept).
    void set_bindings(const InputConfig& cfg);
    // Effective bindings (defaults merged with overrides), for saving to Config.
    const InputConfig& bindings() const { return cfg_; }

    void set_window(ScreenLayout layout, int win_w, int win_h);
    void set_pad_info(PadInfoFn fn) { pad_info_ = std::move(fn); }

    void on_event(const SDL_Event& ev);
    void tick(double dt_seconds);  // moves the right-stick touch cursor
    InputState state() const;
    Device active_device() const { return active_; }

    // The next key press or pad button press becomes the binding for b.
    void begin_capture(Btn b);
    bool capturing() const { return capture_.has_value(); }
    void cancel_capture() { capture_.reset(); }

    // While suppressed, state() is neutral. Events are still tracked, so capture keeps working.
    // Turning suppression on or off clears all held input (keys, pads, mouse).
    void set_suppressed(bool on);
    bool suppressed() const { return suppressed_; }
    // Unmasked state, for diagnostics such as the Controls tab live test.
    InputState raw_state() const;

private:
    struct PadState {
        std::array<bool, SDL_GAMEPAD_BUTTON_COUNT> down{};
        double lx = 0, ly = 0, rx = 0, ry = 0;  // normalized -1..1, SDL orientation (y down)
        bool finger = false;
        double fx = 0, fy = 0;                  // touchpad 0..1
    };

    void rebuild_tables();
    PadInfo info_for(SDL_JoystickID id) const;
    void on_key(const SDL_KeyboardEvent& k);
    void on_pad_button(const SDL_GamepadButtonEvent& b);
    void on_pad_axis(const SDL_GamepadAxisEvent& a);
    void on_pad_touch(const SDL_GamepadTouchpadEvent& t);
    void on_mouse_button(const SDL_MouseButtonEvent& m);
    void on_mouse_motion(const SDL_MouseMotionEvent& m);
    void use_pad(SDL_JoystickID id);
    std::optional<Btn> pad_button_to_btn(SDL_JoystickID id, SDL_GamepadButton b) const;

    InputConfig cfg_;
    SDL_GamepadButton touch_btn_ = SDL_GAMEPAD_BUTTON_RIGHT_STICK;
    std::array<bool, SDL_SCANCODE_COUNT> kb_down_{};
    std::map<SDL_Scancode, Btn> kb_btn_;
    SDL_Scancode circle_key_[4] = {SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,
                                   SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN};  // up, down, left, right
    std::map<SDL_GamepadButton, Btn> pad_btn_;  // explicit gamepad bindings only
    std::map<SDL_JoystickID, PadState> pads_;
    SDL_JoystickID active_pad_ = 0;  // 0 = none
    Device active_ = Device::Keyboard;
    PadInfoFn pad_info_;
    ScreenLayout layout_ = ScreenLayout::Vertical;
    ScreenRect bottom_{};
    float mouse_x_ = 0, mouse_y_ = 0;
    bool mouse_down_ = false;
    double cursor_x_ = 160, cursor_y_ = 120;
    std::optional<Btn> capture_;
    bool suppressed_ = false;
};

using PadSnapshot = hle::PadSnapshot;

// Called by the UI thread with the current mapped pad state; thread-safe.
void input_publish(const InputState& s);

// Thread-safe read of the latest published state; neutral before the first publish.
PadSnapshot input_snapshot();

// Once per UI frame: ticks the mapper and publishes its state (neutral while suppressed) for HID.
void input_frame(InputMapper& mapper, double dt_seconds);

}  // namespace fab
