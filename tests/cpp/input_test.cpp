#include "doctest/doctest.h"

#include <cmath>
#include <filesystem>
#include <system_error>

#include "game/input.hpp"
#include "game/screens.hpp"
#include "platform/config.hpp"

namespace {

SDL_Event key_event(SDL_Scancode sc, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.scancode = sc;
    e.key.down = down;
    e.key.repeat = false;
    e.key.which = 1;
    return e;
}

SDL_Event pad_button_event(SDL_JoystickID id, SDL_GamepadButton b, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
    e.gbutton.which = id;
    e.gbutton.button = static_cast<Uint8>(b);
    e.gbutton.down = down;
    return e;
}

SDL_Event pad_axis_event(SDL_JoystickID id, SDL_GamepadAxis axis, Sint16 value) {
    SDL_Event e{};
    e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    e.gaxis.which = id;
    e.gaxis.axis = static_cast<Uint8>(axis);
    e.gaxis.value = value;
    return e;
}

SDL_Event pad_touch_event(SDL_JoystickID id, SDL_EventType type, float x, float y, int finger) {
    SDL_Event e{};
    e.type = type;
    e.gtouchpad.which = id;
    e.gtouchpad.touchpad = 0;
    e.gtouchpad.finger = finger;
    e.gtouchpad.x = x;
    e.gtouchpad.y = y;
    e.gtouchpad.pressure = 1.0f;
    return e;
}

SDL_Event mouse_button_event(float x, float y, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.which = 1;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.down = down;
    e.button.clicks = 1;
    e.button.x = x;
    e.button.y = y;
    return e;
}

SDL_Event mouse_motion_event(float x, float y) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.which = 1;
    e.motion.x = x;
    e.motion.y = y;
    return e;
}

SDL_Event pad_removed_event(SDL_JoystickID id) {
    SDL_Event e{};
    e.type = SDL_EVENT_GAMEPAD_REMOVED;
    e.gdevice.which = id;
    return e;
}

fab::PadInfo make_pad(SDL_GamepadType type) {
    fab::PadInfo info;
    info.type = type;
    info.label = [](SDL_GamepadButton button) -> SDL_GamepadButtonLabel {
        switch (button) {
            case SDL_GAMEPAD_BUTTON_EAST:  return SDL_GAMEPAD_BUTTON_LABEL_B;
            case SDL_GAMEPAD_BUTTON_SOUTH: return SDL_GAMEPAD_BUTTON_LABEL_A;
            case SDL_GAMEPAD_BUTTON_WEST:  return SDL_GAMEPAD_BUTTON_LABEL_X;
            case SDL_GAMEPAD_BUTTON_NORTH: return SDL_GAMEPAD_BUTTON_LABEL_Y;
            default:                       return SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN;
        }
    };
    return info;
}

}  // namespace

using namespace fab;

TEST_CASE("keyboard_defaults_map_to_hid_bits") {
    fab::InputMapper m;

    struct KeyCheck { SDL_Scancode sc; fab::Btn btn; };
    const KeyCheck checks[] = {
        { SDL_SCANCODE_L,         fab::Btn::A      },
        { SDL_SCANCODE_K,         fab::Btn::B      },
        { SDL_SCANCODE_I,         fab::Btn::X      },
        { SDL_SCANCODE_J,         fab::Btn::Y      },
        { SDL_SCANCODE_RETURN,    fab::Btn::Start  },
        { SDL_SCANCODE_BACKSPACE, fab::Btn::Select },
        { SDL_SCANCODE_RIGHT,     fab::Btn::Right  },
        { SDL_SCANCODE_LEFT,      fab::Btn::Left   },
        { SDL_SCANCODE_UP,        fab::Btn::Up     },
        { SDL_SCANCODE_DOWN,      fab::Btn::Down   },
        { SDL_SCANCODE_Q,         fab::Btn::L      },
        { SDL_SCANCODE_E,         fab::Btn::R      },
    };

    for (const KeyCheck& kc : checks) {
        m.on_event(key_event(kc.sc, true));
        CHECK(m.state().buttons == (1u << fab::hid_bit(kc.btn)));
        CHECK(m.active_device() == fab::Device::Keyboard);
        m.on_event(key_event(kc.sc, false));
        CHECK(m.state().buttons == 0u);
    }

    // Circle pad: W = full up, D = full right.
    m.on_event(key_event(SDL_SCANCODE_W, true));
    CHECK(m.state().circle_y == 156);
    CHECK(m.state().circle_x == 0);
    m.on_event(key_event(SDL_SCANCODE_W, false));

    m.on_event(key_event(SDL_SCANCODE_D, true));
    CHECK(m.state().circle_x == 156);
    CHECK(m.state().circle_y == 0);
    m.on_event(key_event(SDL_SCANCODE_D, false));

    CHECK(m.state().buttons == 0u);
}

TEST_CASE("positional_vs_by_name_face_buttons") {
    fab::InputMapper pos;
    pos.set_pad_info([](SDL_JoystickID) { return make_pad(SDL_GAMEPAD_TYPE_XBOX360); });

    // Positional mapping: EAST -> A, SOUTH -> B
    SUBCASE("positional layout") {
        pos.on_event(pad_button_event(7, SDL_GAMEPAD_BUTTON_EAST, true));
        CHECK(pos.state().buttons == (1u << fab::hid_bit(fab::Btn::A)));
        pos.on_event(pad_button_event(7, SDL_GAMEPAD_BUTTON_EAST, false));

        pos.on_event(pad_button_event(7, SDL_GAMEPAD_BUTTON_SOUTH, true));
        CHECK(pos.state().buttons == (1u << fab::hid_bit(fab::Btn::B)));
        pos.on_event(pad_button_event(7, SDL_GAMEPAD_BUTTON_SOUTH, false));
    }

    SUBCASE("by-name layout") {
        fab::InputConfig cfg;
        cfg.button_layout = fab::ButtonLayout::ByName;
        fab::InputMapper byname(cfg);
        byname.set_pad_info([](SDL_JoystickID) { return make_pad(SDL_GAMEPAD_TYPE_XBOX360); });

        // By-name mapping: EAST is labelled B, SOUTH is labelled A
        byname.on_event(pad_button_event(7, SDL_GAMEPAD_BUTTON_EAST, true));
        CHECK(byname.state().buttons == (1u << fab::hid_bit(fab::Btn::B)));
        byname.on_event(pad_button_event(7, SDL_GAMEPAD_BUTTON_EAST, false));

        byname.on_event(pad_button_event(7, SDL_GAMEPAD_BUTTON_SOUTH, true));
        CHECK(byname.state().buttons == (1u << fab::hid_bit(fab::Btn::A)));
        byname.on_event(pad_button_event(7, SDL_GAMEPAD_BUTTON_SOUTH, false));

        CHECK(byname.active_device() == fab::Device::Xbox);
    }
}

TEST_CASE("stick_deadzone_radial") {
    InputMapper m;
    m.set_pad_info([](SDL_JoystickID) { return make_pad(SDL_GAMEPAD_TYPE_STANDARD); });

    const SDL_JoystickID pad = 1;

    auto send_x = [&](Sint16 v) { m.on_event(pad_axis_event(pad, SDL_GAMEPAD_AXIS_LEFTX, v)); };
    auto send_y = [&](Sint16 v) { m.on_event(pad_axis_event(pad, SDL_GAMEPAD_AXIS_LEFTY, v)); };
    auto reset  = [&]() { send_x(0); send_y(0); };

    // 1) both axes at 0.1 -> magnitude ~0.14 inside the deadzone
    send_x(3277);
    send_y(3277);
    {
        InputState st = m.state();
        CHECK(st.circle_x == 0);
        CHECK(st.circle_y == 0);
    }

    // 2) full deflection on X only
    reset();
    send_x(32767);
    {
        InputState st = m.state();
        CHECK(st.circle_x == 156);
        CHECK(st.circle_y == 0);
    }

    // 3) 0.6 on X -> (0.6 - 0.2) / 0.8 * 156 = 78
    reset();
    send_x(19660);
    {
        InputState st = m.state();
        CHECK(st.circle_x >= 77);
        CHECK(st.circle_x <= 79);
    }

    // 4) radial: x=0.1, y=0.5 (stick down, SDL y positive) -> both components survive the deadzone
    reset();
    send_x(3277);
    send_y(16384);
    {
        InputState st = m.state();
        CHECK(st.circle_x > 0);
        CHECK(st.circle_y < 0);
    }

    // 5) full deflection up (negative SDL Y -> positive circle_y)
    reset();
    send_y(-32767);
    {
        InputState st = m.state();
        CHECK(st.circle_y == 156);
        CHECK(st.circle_x == 0);
    }

    reset();
}

TEST_CASE("mouse_touch_only_inside_bottom_rect") {
    fab::InputMapper m;
    m.set_window(fab::ScreenLayout::Vertical, 400, 480);

    fab::ScreenRects r = fab::layout_screens(fab::ScreenLayout::Vertical, 400, 480);

    const int bx = r.bottom.x + r.bottom.w / 2;
    const int by = r.bottom.y + r.bottom.h / 2;
    const int tx = r.top.x + r.top.w / 2;
    const int ty = r.top.y + r.top.h / 2;

    // 1) press inside the top rect -> no touch
    m.on_event(mouse_button_event((float)tx, (float)ty, true));
    CHECK(!m.state().touch);
    m.on_event(mouse_button_event((float)tx, (float)ty, false));

    // 2) press inside the bottom rect -> touch mapped to screen centre
    m.on_event(mouse_button_event((float)bx, (float)by, true));
    CHECK(m.state().touch);
    CHECK(m.state().touch_x >= 150);
    CHECK(m.state().touch_x <= 170);
    CHECK(m.state().touch_y >= 110);
    CHECK(m.state().touch_y <= 130);

    // 3) drag out of the bottom rect while held -> touch released
    m.on_event(mouse_motion_event((float)tx, (float)ty));
    CHECK(!m.state().touch);

    // 4) release outside -> still no touch
    m.on_event(mouse_button_event((float)tx, (float)ty, false));
    CHECK(!m.state().touch);
}

TEST_CASE("right_stick_cursor_moves_and_taps") {
    fab::InputMapper m;

    CHECK(!m.state().touch);

    m.on_event(pad_axis_event(2, SDL_GAMEPAD_AXIS_RIGHTX, 32767));
    m.tick(0.1);
    m.on_event(pad_axis_event(2, SDL_GAMEPAD_AXIS_RIGHTX, 0));

    m.on_event(pad_button_event(2, SDL_GAMEPAD_BUTTON_RIGHT_STICK, true));
    CHECK(m.state().touch);
    CHECK(m.state().touch_x >= 170);
    CHECK(m.state().touch_x <= 180);
    CHECK(m.state().touch_y >= 119);
    CHECK(m.state().touch_y <= 121);

    m.on_event(pad_button_event(2, SDL_GAMEPAD_BUTTON_RIGHT_STICK, false));
    CHECK(!m.state().touch);
}

TEST_CASE("dualsense_touchpad_maps_to_bottom_screen") {
    fab::InputMapper m;
    m.set_pad_info([](SDL_JoystickID) { return make_pad(SDL_GAMEPAD_TYPE_PS5); });

    SUBCASE("touch down at top-right corner maps to bottom-right of screen") {
        SDL_Event e = pad_touch_event(4, SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN, 1.0f, 1.0f, 0);
        m.on_event(e);
        CHECK(m.state().touch == true);
        CHECK(m.state().touch_x == 319);
        CHECK(m.state().touch_y == 239);
    }

    SUBCASE("motion to origin maps to top-left of screen") {
        SDL_Event down = pad_touch_event(4, SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN, 0.5f, 0.5f, 0);
        m.on_event(down);
        SDL_Event motion = pad_touch_event(4, SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION, 0.0f, 0.0f, 0);
        m.on_event(motion);
        CHECK(m.state().touch == true);
        CHECK(m.state().touch_x == 0);
        CHECK(m.state().touch_y == 0);
    }

    SUBCASE("active device is PlayStation") {
        SDL_Event down = pad_touch_event(4, SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN, 1.0f, 1.0f, 0);
        m.on_event(down);
        CHECK(m.active_device() == fab::Device::PlayStation);
    }

    SUBCASE("touch up clears touch state") {
        SDL_Event down = pad_touch_event(4, SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN, 1.0f, 1.0f, 0);
        m.on_event(down);
        CHECK(m.state().touch == true);
        SDL_Event up = pad_touch_event(4, SDL_EVENT_GAMEPAD_TOUCHPAD_UP, 0.0f, 0.0f, 0);
        m.on_event(up);
        CHECK(m.state().touch == false);
    }
}

TEST_CASE("input_hotplug_remove_readd_keeps_working") {
    fab::InputMapper m;
    m.set_pad_info([](SDL_JoystickID) { return make_pad(SDL_GAMEPAD_TYPE_XBOX360); });

    // 1) Press and release SOUTH on pad id 3 (positional default: SOUTH -> Btn::B)
    m.on_event(pad_button_event(3, SDL_GAMEPAD_BUTTON_SOUTH, true));
    CHECK(m.state().buttons == (1u << fab::hid_bit(fab::Btn::B)));
    m.on_event(pad_button_event(3, SDL_GAMEPAD_BUTTON_SOUTH, false));

    // 2) Press and hold SOUTH again, then hot-remove the pad
    m.on_event(pad_button_event(3, SDL_GAMEPAD_BUTTON_SOUTH, true));
    CHECK(m.state().buttons == (1u << fab::hid_bit(fab::Btn::B)));
    m.on_event(pad_removed_event(3));
    CHECK(m.state().buttons == 0u);
    CHECK(m.active_device() == fab::Device::Keyboard);

    // 3) Re-add the same pad id
    SDL_Event added{};
    added.type = SDL_EVENT_GAMEPAD_ADDED;
    added.gdevice.which = 3;
    m.on_event(added);

    // 4) Press SOUTH again -> mapper works and re-detects an Xbox-class pad
    m.on_event(pad_button_event(3, SDL_GAMEPAD_BUTTON_SOUTH, true));
    CHECK(m.state().buttons == (1u << fab::hid_bit(fab::Btn::B)));
    CHECK(m.active_device() == fab::Device::Xbox);
}

TEST_CASE("input_two_pads_last_used_wins") {
    const SDL_JoystickID pad1 = 1;
    const SDL_JoystickID pad2 = 2;

    fab::InputMapper m;
    m.set_pad_info([](SDL_JoystickID) { return make_pad(SDL_GAMEPAD_TYPE_XBOX360); });

    // 1) Pad 1 presses SOUTH (mapped to B) and holds it.
    m.on_event(pad_button_event(pad1, SDL_GAMEPAD_BUTTON_SOUTH, true));
    CHECK(m.state().buttons == (1u << fab::hid_bit(fab::Btn::B)));

    // 2) Pad 2 becomes the last used pad; only its EAST (mapped to A) counts.
    m.on_event(pad_button_event(pad2, SDL_GAMEPAD_BUTTON_EAST, true));
    CHECK(m.state().buttons == (1u << fab::hid_bit(fab::Btn::A)));

    // 3) Pad 2 releases EAST; pad 2 is still last used, so nothing is set.
    m.on_event(pad_button_event(pad2, SDL_GAMEPAD_BUTTON_EAST, false));
    CHECK(m.state().buttons == 0u);

    // 4) Pad 1 becomes active again and still holds SOUTH (B), plus START.
    m.on_event(pad_button_event(pad1, SDL_GAMEPAD_BUTTON_START, true));
    CHECK(m.state().buttons == ((1u << fab::hid_bit(fab::Btn::B)) | (1u << fab::hid_bit(fab::Btn::Start))));
}

TEST_CASE("rebind_capture_replaces_binding_and_persists") {
    InputMapper m;
    m.begin_capture(Btn::A);
    CHECK(m.capturing());

    // Capture: press P, then release -> capture ends and A is bound to P.
    m.on_event(key_event(SDL_SCANCODE_P, true));
    m.on_event(key_event(SDL_SCANCODE_P, false));
    CHECK(!m.capturing());

    // Old binding (L) no longer triggers A.
    m.on_event(key_event(SDL_SCANCODE_L, true));
    CHECK(m.state().buttons == 0u);
    m.on_event(key_event(SDL_SCANCODE_L, false));

    // New binding (P) triggers A.
    m.on_event(key_event(SDL_SCANCODE_P, true));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::A)));
    m.on_event(key_event(SDL_SCANCODE_P, false));

    // Persist the rebind and reload it.
    Config cfg;
    cfg.input = m.bindings();
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "fabstyle_input_rebind_test.ini";
    CHECK(save_config(path, cfg));

    Config loaded;
    CHECK(load_config(path, loaded));

    // A mapper built from the loaded config honours the new binding.
    InputMapper m2(loaded.input);
    m2.on_event(key_event(SDL_SCANCODE_P, true));
    CHECK(m2.state().buttons == (1u << hid_bit(Btn::A)));
    m2.on_event(key_event(SDL_SCANCODE_P, false));

    m2.on_event(key_event(SDL_SCANCODE_L, true));
    CHECK(m2.state().buttons == 0u);
    m2.on_event(key_event(SDL_SCANCODE_L, false));

    std::error_code ec;
    std::filesystem::remove(path, ec);
}

TEST_CASE("capture_reassigns_key_from_other_action") {
    InputMapper m;

    m.begin_capture(Btn::A);
    CHECK(m.capturing());

    // Q previously mapped to Btn::L; capturing A must steal it.
    m.on_event(key_event(SDL_SCANCODE_Q, true));
    m.on_event(key_event(SDL_SCANCODE_Q, false));
    CHECK(!m.capturing());

    m.on_event(key_event(SDL_SCANCODE_Q, true));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::A)));  // exactly A; L must no longer fire
    m.on_event(key_event(SDL_SCANCODE_Q, false));
    CHECK(m.state().buttons == 0u);
}

TEST_CASE("capture_y_onto_q_unbinds_previous_owner") {
    InputMapper m;
    m.begin_capture(Btn::Y);

    // Capture: press and release Q -> Y is now bound to Q (L released from Q).
    m.on_event(key_event(SDL_SCANCODE_Q, true));
    m.on_event(key_event(SDL_SCANCODE_Q, false));

    // Q now yields exactly Y; the previous owner of Q (L) was unbound.
    m.on_event(key_event(SDL_SCANCODE_Q, true));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::Y)));
    m.on_event(key_event(SDL_SCANCODE_Q, false));
    CHECK(m.state().buttons == 0u);

    // L still owns A.
    m.on_event(key_event(SDL_SCANCODE_L, true));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::A)));
    m.on_event(key_event(SDL_SCANCODE_L, false));
}

TEST_CASE("capture_onto_circle_key_moves_it") {
    InputMapper m;
    m.begin_capture(Btn::A);

    // Capture the key that normally drives the circle pad (W = CircleUp).
    m.on_event(key_event(SDL_SCANCODE_W, true));
    m.on_event(key_event(SDL_SCANCODE_W, false));

    // W is now bound to A: it presses the button and no longer moves the stick.
    m.on_event(key_event(SDL_SCANCODE_W, true));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::A)));
    CHECK(m.state().circle_y == 0);
    m.on_event(key_event(SDL_SCANCODE_W, false));
}

TEST_CASE("capture_pad_button_moves_other_owner") {
    InputMapper m;
    m.set_pad_info([](SDL_JoystickID) { return make_pad(SDL_GAMEPAD_TYPE_XBOX360); });
    m.begin_capture(Btn::A);

    // 1) The capture press: consumed, nothing reaches the game.
    m.on_event(pad_button_event(1, SDL_GAMEPAD_BUTTON_DPAD_UP, true));
    m.on_event(pad_button_event(1, SDL_GAMEPAD_BUTTON_DPAD_UP, false));

    // 2) D-pad up now drives the captured button A instead of Btn::Up.
    m.on_event(pad_button_event(1, SDL_GAMEPAD_BUTTON_DPAD_UP, true));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::A)));
    m.on_event(pad_button_event(1, SDL_GAMEPAD_BUTTON_DPAD_UP, false));
}

TEST_CASE("pad_noise_does_not_steal_active_pad") {
    InputMapper m;
    m.set_pad_info([](SDL_JoystickID) { return make_pad(SDL_GAMEPAD_TYPE_XBOX360); });

    // 1) Pad 1 presses and holds B.
    m.on_event(pad_button_event(1, SDL_GAMEPAD_BUTTON_SOUTH, true));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::B)));

    // 2) Pad 2 sends a tiny stick nudge inside the deadzone: pad 1 stays active.
    m.on_event(pad_axis_event(2, SDL_GAMEPAD_AXIS_LEFTX, 1000));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::B)));

    // 3) Pad 2 sends a trigger axis event: still no handover.
    m.on_event(pad_axis_event(2, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::B)));

    // 4) Pad 2 pushes the stick past the deadzone: it takes over and holds nothing.
    m.on_event(pad_axis_event(2, SDL_GAMEPAD_AXIS_LEFTX, 32767));
    CHECK(m.state().buttons == 0u);
}

TEST_CASE("input_replug_new_id_and_inactive_removal") {
    InputMapper m;
    m.set_pad_info([](SDL_JoystickID) { return make_pad(SDL_GAMEPAD_TYPE_XBOX360); });

    // 1) Pad 1 presses SOUTH (== B on positional default layout) and holds it.
    m.on_event(pad_button_event(1, SDL_GAMEPAD_BUTTON_SOUTH, true));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::B)));

    // 2) Pad 2 presses EAST (== A) and becomes the active device.
    m.on_event(pad_button_event(2, SDL_GAMEPAD_BUTTON_EAST, true));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::A)));

    // 3) Removing the inactive pad must not disturb the active one.
    m.on_event(pad_removed_event(1));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::A)));
    CHECK(m.active_device() == Device::Xbox);

    // 4) Removing the active pad clears input and falls back to keyboard.
    m.on_event(pad_removed_event(2));
    CHECK(m.state().buttons == 0u);
    CHECK(m.active_device() == Device::Keyboard);

    // 5) Replug with a brand new instance id: it is accepted as the active pad.
    SDL_Event added{};
    added.type = SDL_EVENT_GAMEPAD_ADDED;
    added.gdevice.which = 4;
    m.on_event(added);

    m.on_event(pad_button_event(4, SDL_GAMEPAD_BUTTON_SOUTH, true));
    CHECK(m.state().buttons == (1u << hid_bit(Btn::B)));
    CHECK(m.active_device() == Device::Xbox);
}

TEST_CASE("touch_button_is_not_a_hid_button") {
    InputConfig cfg;
    cfg.touch_button = "leftshoulder";
    InputMapper m(cfg);
    m.set_pad_info([](SDL_JoystickID) { return make_pad(SDL_GAMEPAD_TYPE_STANDARD); });

    SUBCASE("press taps without setting the L bit") {
        m.on_event(pad_button_event(1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true));
        CHECK(m.state().touch == true);
        CHECK(m.state().buttons == 0u);
    }

    SUBCASE("release clears the tap") {
        m.on_event(pad_button_event(1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true));
        m.on_event(pad_button_event(1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false));
        CHECK(m.state().touch == false);
    }
}

TEST_CASE("keyboard_diagonal_is_unit_length") {
    InputMapper m;

    m.on_event(key_event(SDL_SCANCODE_W, true));
    m.on_event(key_event(SDL_SCANCODE_D, true));

    const int x = m.state().circle_x;
    const int y = m.state().circle_y;

    // 156 / sqrt(2) is about 110.3 on each axis.
    CHECK(x >= 109);
    CHECK(x <= 111);
    CHECK(y >= 109);
    CHECK(y <= 111);

    const double length = std::sqrt(static_cast<double>(x) * x + static_cast<double>(y) * y);
    CHECK(length <= 157.0);

    m.on_event(key_event(SDL_SCANCODE_W, false));
    m.on_event(key_event(SDL_SCANCODE_D, false));
    CHECK(m.state().circle_x == 0);
    CHECK(m.state().circle_y == 0);
}

TEST_CASE("input_frame_publishes_mapper_state_and_neutral_while_suppressed")
{
    fab::InputMapper m;
    fab::input_publish(fab::InputState{}); // reset published state first

    m.on_event(key_event(SDL_SCANCODE_L, true)); // L is button A
    fab::input_frame(m, 0.016);
    CHECK(fab::input_snapshot().buttons == (1u << fab::hid_bit(fab::Btn::A)));

    m.on_event(key_event(SDL_SCANCODE_W, true)); // circle pad up
    fab::input_frame(m, 0.016);
    CHECK(fab::input_snapshot().circle_y == 156);

    m.set_suppressed(true);
    fab::input_frame(m, 0.016);
    CHECK(fab::input_snapshot().buttons == 0u);
    CHECK(fab::input_snapshot().circle_y == 0);

    m.set_suppressed(false);
    m.on_event(key_event(SDL_SCANCODE_K, true)); // button B
    fab::input_frame(m, 0.016);
    CHECK(fab::input_snapshot().buttons == (1u << fab::hid_bit(fab::Btn::B)));
}
