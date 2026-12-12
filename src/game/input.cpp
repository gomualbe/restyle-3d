#include "game/input.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <string>

namespace fab {

namespace {

std::optional<Btn> btn_from_name(const std::string& s)
{
    static const struct { const char* name; Btn btn; } table[] = {
        {"A",      Btn::A},
        {"B",      Btn::B},
        {"Select", Btn::Select},
        {"Start",  Btn::Start},
        {"Right",  Btn::Right},
        {"Left",   Btn::Left},
        {"Up",     Btn::Up},
        {"Down",   Btn::Down},
        {"R",      Btn::R},
        {"L",      Btn::L},
        {"X",      Btn::X},
        {"Y",      Btn::Y}
    };

    for (const auto& entry : table) {
        if (s == entry.name) {
            return entry.btn;
        }
    }
    return std::nullopt;
}

std::string btn_name(Btn b)
{
    switch (b) {
        case Btn::A:      return "A";
        case Btn::B:      return "B";
        case Btn::Select: return "Select";
        case Btn::Start:  return "Start";
        case Btn::Right:  return "Right";
        case Btn::Left:   return "Left";
        case Btn::Up:     return "Up";
        case Btn::Down:   return "Down";
        case Btn::R:      return "R";
        case Btn::L:      return "L";
        case Btn::X:      return "X";
        case Btn::Y:      return "Y";
        default:          return "";
    }
}

bool is_known_action(const std::string& name)
{
    if (btn_from_name(name).has_value()) return true;
    return name == "CircleUp" || name == "CircleDown"
        || name == "CircleLeft" || name == "CircleRight";
}

std::map<std::string, std::string> default_keyboard()
{
    return {
        {"A",          "L"},
        {"B",          "K"},
        {"X",          "I"},
        {"Y",          "J"},
        {"Select",     "Backspace"},
        {"Start",      "Return"},
        {"Right",      "Right"},
        {"Left",       "Left"},
        {"Up",         "Up"},
        {"Down",       "Down"},
        {"L",          "Q"},
        {"R",          "E"},
        {"CircleUp",   "W"},
        {"CircleDown", "S"},
        {"CircleLeft", "A"},
        {"CircleRight","D"}
    };
}

std::map<std::string, std::string> default_gamepad()
{
    return {
        {"Select", "back"},
        {"Start",  "start"},
        {"L",      "leftshoulder"},
        {"R",      "rightshoulder"},
        {"Up",     "dpup"},
        {"Down",   "dpdown"},
        {"Left",   "dpleft"},
        {"Right",  "dpright"}
    };
}

bool valid_key(const std::string& name)
{
    return SDL_GetScancodeFromName(name.c_str()) != SDL_SCANCODE_UNKNOWN;
}

bool valid_pad_button(const std::string& name)
{
    return SDL_GetGamepadButtonFromString(name.c_str()) != SDL_GAMEPAD_BUTTON_INVALID;
}

std::map<std::string, std::string> merge_maps(const std::map<std::string, std::string>& defaults,
                                              const std::map<std::string, std::string>& overrides,
                                              bool (*valid)(const std::string&))
{
    std::map<std::string, std::string> result = defaults;

    for (const auto& entry : overrides) {
        const std::string& key = entry.first;
        const std::string& value = entry.second;

        if (!is_known_action(key)) continue;

        if (value.empty() || valid == nullptr || !valid(value)) {
            std::fprintf(stderr, "warning: ignoring config binding %s = %s\n", key.c_str(), value.c_str());
            continue;
        }

        result[key] = value;
    }

    return result;
}

SDL_GamepadButton touch_button_from(const std::string& name)
{
    if (name == "right_stick_press") {
        return SDL_GAMEPAD_BUTTON_RIGHT_STICK;
    }

    SDL_GamepadButton b = SDL_GetGamepadButtonFromString(name.c_str());
    if (b != SDL_GAMEPAD_BUTTON_INVALID) {
        return b;
    }

    return SDL_GAMEPAD_BUTTON_RIGHT_STICK;
}

void radial_deadzone(double& x, double& y, double dz)
{
    const double mag = std::sqrt(x * x + y * y);

    if (mag <= dz) {
        x = 0.0;
        y = 0.0;
        return;
    }

    const double scale = std::min((mag - dz) / (1.0 - dz), 1.0);

    x = x / mag * scale;
    y = y / mag * scale;
}

Device device_for(const PadInfo& info)
{
    switch (info.type) {
        case SDL_GAMEPAD_TYPE_XBOX360:
        case SDL_GAMEPAD_TYPE_XBOXONE:
            return Device::Xbox;

        case SDL_GAMEPAD_TYPE_PS3:
        case SDL_GAMEPAD_TYPE_PS4:
        case SDL_GAMEPAD_TYPE_PS5:
            return Device::PlayStation;

        default:
            return Device::Generic;
    }
}

void assign_capture(std::map<std::string, std::string>& m, Btn b, const std::string& value)
{
    const std::string name = btn_name(b);

    for (auto it = m.begin(); it != m.end();) {
        if (it->first != name && it->second == value) {
            it = m.erase(it);
        } else {
            ++it;
        }
    }

    m[name] = value;
}

void clamp_unit_circle(double& x, double& y)
{
    double mag = std::hypot(x, y);
    if (mag > 1.0) {
        x /= mag;
        y /= mag;
    }
}

}  // namespace

InputMapper::InputMapper()
{
    set_bindings(InputConfig{});
}

InputMapper::InputMapper(const InputConfig& cfg)
{
    set_bindings(cfg);
}

void InputMapper::set_bindings(const InputConfig& cfg)
{
    cfg_ = cfg;
    cfg_.keyboard = merge_maps(default_keyboard(), cfg.keyboard, valid_key);
    cfg_.gamepad  = merge_maps(default_gamepad(),  cfg.gamepad,  valid_pad_button);
    touch_btn_    = touch_button_from(cfg.touch_button);
    rebuild_tables();
}

void InputMapper::rebuild_tables()
{
    kb_btn_.clear();
    pad_btn_.clear();
    for (SDL_Scancode& s : circle_key_) s = SDL_SCANCODE_UNKNOWN;

    for (const auto& [action, key] : cfg_.keyboard) {
        const SDL_Scancode sc = SDL_GetScancodeFromName(key.c_str());
        if (sc == SDL_SCANCODE_UNKNOWN) continue;
        if (const std::optional<Btn> b = btn_from_name(action)) {
            kb_btn_[sc] = *b;
        } else if (action == "CircleUp") {
            circle_key_[0] = sc;
        } else if (action == "CircleDown") {
            circle_key_[1] = sc;
        } else if (action == "CircleLeft") {
            circle_key_[2] = sc;
        } else if (action == "CircleRight") {
            circle_key_[3] = sc;
        }
    }

    for (const auto& [action, button] : cfg_.gamepad) {
        const SDL_GamepadButton pb = SDL_GetGamepadButtonFromString(button.c_str());
        if (pb == SDL_GAMEPAD_BUTTON_INVALID) continue;
        if (const std::optional<Btn> b = btn_from_name(action)) {
            pad_btn_[pb] = *b;
        }
    }
}

void InputMapper::set_window(ScreenLayout layout, int win_w, int win_h)
{
    layout_ = layout;
    bottom_ = layout_screens(layout, win_w, win_h).bottom;
}

PadInfo InputMapper::info_for(SDL_JoystickID id) const
{
    if (!pad_info_) return PadInfo{};
    return pad_info_(id);
}

void InputMapper::use_pad(SDL_JoystickID id)
{
    pads_[id];
    active_pad_ = id;
    active_ = device_for(info_for(id));
}

void InputMapper::on_pad_button(const SDL_GamepadButtonEvent& b)
{
    if (b.button >= SDL_GAMEPAD_BUTTON_COUNT) return;

    if (capture_.has_value() && b.down) {
        const char* s = SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(b.button));
        if (s != nullptr && *s != '\0') {
            assign_capture(cfg_.gamepad, *capture_, s);
            rebuild_tables();
            capture_.reset();
        }
        return;
    }

    use_pad(b.which);
    pads_[b.which].down[b.button] = b.down;
}

void InputMapper::on_pad_axis(const SDL_GamepadAxisEvent& a)
{
    const double v = std::clamp(a.value / 32767.0, -1.0, 1.0);
    PadState& p = pads_[a.which];

    double magnitude = 0.0;

    switch (static_cast<SDL_GamepadAxis>(a.axis)) {
        case SDL_GAMEPAD_AXIS_LEFTX:
            p.lx = v;
            magnitude = std::hypot(p.lx, p.ly);
            break;
        case SDL_GAMEPAD_AXIS_LEFTY:
            p.ly = v;
            magnitude = std::hypot(p.lx, p.ly);
            break;
        case SDL_GAMEPAD_AXIS_RIGHTX:
            p.rx = v;
            magnitude = std::hypot(p.rx, p.ry);
            break;
        case SDL_GAMEPAD_AXIS_RIGHTY:
            p.ry = v;
            magnitude = std::hypot(p.rx, p.ry);
            break;
        default:
            return;  // triggers and others never make a pad active
    }

    if (magnitude > cfg_.deadzone) {
        use_pad(a.which);
    }
}

void InputMapper::on_pad_touch(const SDL_GamepadTouchpadEvent& t)
{
    if (t.finger != 0) return;
    use_pad(t.which);
    PadState& p = pads_[t.which];
    if (t.type == SDL_EVENT_GAMEPAD_TOUCHPAD_UP) {
        p.finger = false;
        return;
    }
    p.finger = true;
    p.fx = std::clamp((double)t.x, 0.0, 1.0);
    p.fy = std::clamp((double)t.y, 0.0, 1.0);
}

void InputMapper::on_mouse_button(const SDL_MouseButtonEvent& m)
{
    if (m.button != SDL_BUTTON_LEFT) return;
    mouse_down_ = m.down;
    mouse_x_ = m.x;
    mouse_y_ = m.y;
}

void InputMapper::on_mouse_motion(const SDL_MouseMotionEvent& m)
{
    mouse_x_ = m.x;
    mouse_y_ = m.y;
}

void InputMapper::on_key(const SDL_KeyboardEvent& k)
{
    if (k.repeat || k.scancode >= SDL_SCANCODE_COUNT) return;

    if (capture_.has_value() && k.down) {
        const char* s = SDL_GetScancodeName(k.scancode);
        if (s != nullptr && *s != '\0') {
            assign_capture(cfg_.keyboard, *capture_, s);
            rebuild_tables();
            capture_.reset();
        }
        return;
    }

    kb_down_[static_cast<size_t>(k.scancode)] = k.down;
    if (k.down) active_ = Device::Keyboard;
}

void InputMapper::on_event(const SDL_Event& ev)
{
    switch (ev.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            on_key(ev.key);
            break;

        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            on_pad_button(ev.gbutton);
            break;

        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            on_pad_axis(ev.gaxis);
            break;

        case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
        case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
        case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
            on_pad_touch(ev.gtouchpad);
            break;

        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            on_mouse_button(ev.button);
            break;

        case SDL_EVENT_MOUSE_MOTION:
            on_mouse_motion(ev.motion);
            break;

        case SDL_EVENT_GAMEPAD_REMOVED:
            pads_.erase(ev.gdevice.which);
            if (active_pad_ == ev.gdevice.which) {
                active_pad_ = 0;
                active_ = Device::Keyboard;
            }
            break;

        default:
            break;
    }
}

void InputMapper::tick(double dt_seconds)
{
    if (suppressed_ || active_pad_ == 0) return;
    auto it = pads_.find(active_pad_);
    if (it == pads_.end()) return;

    double x = it->second.rx;
    double y = it->second.ry;
    radial_deadzone(x, y, cfg_.deadzone);

    const double speed = 150.0 * cfg_.cursor_speed * dt_seconds;
    cursor_x_ = std::clamp(cursor_x_ + x * speed, 0.0, 319.0);
    cursor_y_ = std::clamp(cursor_y_ + y * speed, 0.0, 239.0);
}

InputState InputMapper::raw_state() const
{
    InputState s{};

    // (a) keyboard bindings
    for (const auto& kv : kb_btn_) {
        if (kb_down_[kv.first]) s.buttons |= 1u << hid_bit(kv.second);
    }

    // (b) active gamepad buttons
    const PadState* pad = nullptr;
    if (active_pad_ != 0) {
        auto it = pads_.find(active_pad_);
        if (it != pads_.end()) pad = &it->second;
    }
    if (pad) {
        for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i) {
            if (!pad->down[i] || i == touch_btn_) continue;
            auto b = pad_button_to_btn(active_pad_, static_cast<SDL_GamepadButton>(i));
            if (b.has_value()) s.buttons |= 1u << hid_bit(*b);
        }
    }

    // (c) circle stick / d-pad
    double cx = 0.0, cy = 0.0;
    if (pad) {
        cx = pad->lx;
        cy = -pad->ly;
        radial_deadzone(cx, cy, cfg_.deadzone);
    }
    if (cx == 0 && cy == 0) {
        auto held = [&](SDL_Scancode sc) {
            return sc != SDL_SCANCODE_UNKNOWN && kb_down_[sc];
        };
        cx = static_cast<double>(held(circle_key_[3]) - held(circle_key_[2]));
        cy = static_cast<double>(held(circle_key_[0]) - held(circle_key_[1]));
    }
    clamp_unit_circle(cx, cy);
    s.circle_x = static_cast<int16_t>(std::lround(std::clamp(cx, -1.0, 1.0) * 156));
    s.circle_y = static_cast<int16_t>(std::lround(std::clamp(cy, -1.0, 1.0) * 156));

    // (d) touch: first match wins
    if (pad && pad->down[touch_btn_]) {
        s.touch   = true;
        s.touch_x = static_cast<uint16_t>(std::clamp(std::lround(cursor_x_), 0L, 319L));
        s.touch_y = static_cast<uint16_t>(std::clamp(std::lround(cursor_y_), 0L, 239L));
    } else if (pad && pad->finger) {
        s.touch   = true;
        s.touch_x = static_cast<uint16_t>(std::lround(pad->fx * 319));
        s.touch_y = static_cast<uint16_t>(std::lround(pad->fy * 239));
    } else if (mouse_down_ &&
               mouse_x_ >= bottom_.x && mouse_x_ < bottom_.x + bottom_.w &&
               mouse_y_ >= bottom_.y && mouse_y_ < bottom_.y + bottom_.h) {
        s.touch   = true;
        s.touch_x = static_cast<uint16_t>(std::clamp(std::lround((mouse_x_ - bottom_.x) * 320.0 / bottom_.w), 0L, 319L));
        s.touch_y = static_cast<uint16_t>(std::clamp(std::lround((mouse_y_ - bottom_.y) * 240.0 / bottom_.h), 0L, 239L));
    }

    return s;
}

std::optional<Btn> InputMapper::pad_button_to_btn(SDL_JoystickID id, SDL_GamepadButton b) const
{
    auto it = pad_btn_.find(b);
    if (it != pad_btn_.end()) return it->second;

    switch (b) {
        case SDL_GAMEPAD_BUTTON_EAST:
        case SDL_GAMEPAD_BUTTON_SOUTH:
        case SDL_GAMEPAD_BUTTON_NORTH:
        case SDL_GAMEPAD_BUTTON_WEST:
            break;
        default:
            return std::nullopt;
    }

    if (cfg_.button_layout == ButtonLayout::ByName) {
        PadInfo info = info_for(id);
        if (info.label) {
            switch (info.label(b)) {
                case SDL_GAMEPAD_BUTTON_LABEL_A: return Btn::A;
                case SDL_GAMEPAD_BUTTON_LABEL_B: return Btn::B;
                case SDL_GAMEPAD_BUTTON_LABEL_X: return Btn::X;
                case SDL_GAMEPAD_BUTTON_LABEL_Y: return Btn::Y;
                default: break;  // fall through to positional mapping
            }
        }
    }

    switch (b) {
        case SDL_GAMEPAD_BUTTON_EAST:  return Btn::A;
        case SDL_GAMEPAD_BUTTON_SOUTH: return Btn::B;
        case SDL_GAMEPAD_BUTTON_NORTH: return Btn::X;
        case SDL_GAMEPAD_BUTTON_WEST:  return Btn::Y;
        default: break;
    }
    return std::nullopt;
}

void InputMapper::set_suppressed(bool on)
{
    if (on == suppressed_) return;
    suppressed_ = on;
    kb_down_.fill(false);
    for (auto& kv : pads_) kv.second = PadState{};
    mouse_down_ = false;
}

InputState InputMapper::state() const
{
    if (suppressed_) {
        return InputState{};
    }
    return raw_state();
}

void InputMapper::begin_capture(Btn b)
{
    capture_ = b;
}

namespace {

std::mutex g_pad_mu;
hle::PadSnapshot g_pad_snap;

}  // namespace

void input_publish(const InputState& s) {
    std::lock_guard<std::mutex> lk(g_pad_mu);
    g_pad_snap.buttons  = s.buttons;
    g_pad_snap.circle_x = s.circle_x;
    g_pad_snap.circle_y = s.circle_y;
    g_pad_snap.touching = s.touch;
    g_pad_snap.touch_x  = s.touch_x;
    g_pad_snap.touch_y  = s.touch_y;
}

PadSnapshot input_snapshot() {
    std::lock_guard<std::mutex> lk(g_pad_mu);
    return g_pad_snap;
}

void input_frame(InputMapper& mapper, double dt_seconds)
{
    mapper.tick(dt_seconds);
    input_publish(mapper.state()); // state() is already neutral while suppressed
}

}  // namespace fab
