#include "ui/settings_ui.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <utility>

#include "imgui.h"

#include "platform/utf8path.hpp"
#include "ui/glyphs.hpp"

namespace fab {

bool overlay_toggle_requested(OverlayChord& chord, const OverlayInput& in, double dt_seconds) {
    if (in.esc_pressed || in.f1_pressed || in.guide_pressed) {
        return true;
    }

    if (in.select_held && in.start_held) {
        chord.held += dt_seconds;
        if (chord.held >= 1.0 && !chord.fired) {
            chord.fired = true;
            return true;
        }
        return false;
    }

    chord.held = 0.0;
    chord.fired = false;
    return false;
}

std::string third_party_text(const std::filesystem::path& dir) {
    const std::filesystem::path p = dir / "THIRD_PARTY_NOTICES.txt";

    std::ifstream in(p, std::ios::in | std::ios::binary);
    if (!in) {
        return "Third-party notices not found";
    }

    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::vector<std::string> disabled_item_ids(const SettingsContext& ctx) {
    std::vector<std::string> out;

    if (!ctx.caps.rendering) {
        out.push_back("video.scale");
        out.push_back("video.filter");
    }

    if (!ctx.caps.audio) {
        out.push_back("audio.master");
        out.push_back("audio.music");
        out.push_back("audio.voice");
        out.push_back("audio.sfx");
    }

    return out;
}

SettingsResult persist(const SettingsContext& ctx) {
    if (!ctx.cfg || !save_config(ctx.config_file, *ctx.cfg)) {
        return SettingsResult::None;
    }
    return SettingsResult::Applied;
}

SettingsResult set_game_variant(SettingsContext& ctx, GameVariant v) {
    if (ctx.cfg->game.variant == v) {
        return SettingsResult::None;
    }
    ctx.cfg->game.variant = v;
    (void)persist(ctx);  // best-effort save; in-memory change stands either way
    return SettingsResult::RestartRequired;
}

void set_overlay_guest_paused(GuestRunner& runner, bool open) {
    if (open) {
        runner.pause();
    } else {
        runner.resume();
    }
}

SettingsResult set_video_size(SettingsContext& ctx, int width, int height) {
    if (!ctx.cfg) return SettingsResult::None;
    ctx.cfg->video.width  = std::clamp(width, 320, 7680);
    ctx.cfg->video.height = std::clamp(height, 240, 4320);
    return persist(ctx);
}

std::string pad_button_label(const std::string& button, Device d) {
    const SDL_GamepadButton b = SDL_GetGamepadButtonFromString(button.c_str());

    if (b == SDL_GAMEPAD_BUTTON_INVALID) return button;

    const bool ps = (d == Device::PlayStation);

    switch (b) {
        case SDL_GAMEPAD_BUTTON_SOUTH:
            return ps ? "Cross" : "A";
        case SDL_GAMEPAD_BUTTON_EAST:
            return ps ? "Circle" : "B";
        case SDL_GAMEPAD_BUTTON_WEST:
            return ps ? "Square" : "X";
        case SDL_GAMEPAD_BUTTON_NORTH:
            return ps ? "Triangle" : "Y";
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
            return ps ? "L1" : "LB";
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
            return ps ? "R1" : "RB";
        case SDL_GAMEPAD_BUTTON_START:
            return ps ? "Options" : "Start";
        case SDL_GAMEPAD_BUTTON_BACK:
            return ps ? "Share" : "Select";
        default:
            return button;
    }
}

std::string binding_label(const InputConfig& eff, const std::string& action, Btn b, Device d, ButtonLayout layout) {
    if (d != Device::Keyboard) {
        auto it = eff.gamepad.find(action);
        if (it != eff.gamepad.end()) return pad_button_label(it->second, d);
    }
    auto it = eff.keyboard.find(action);
    if (it != eff.keyboard.end()) return it->second;
    return std::string(glyph_for(b, d, layout));
}

void overlay_track_event(const SDL_Event& e, OverlayInput& oi, bool capturing, bool text_input) {
    const bool toggles_allowed = !capturing && !text_input;

    switch (e.type) {
        case SDL_EVENT_KEY_DOWN:
            if (!e.key.repeat && toggles_allowed) {
                if (e.key.scancode == SDL_SCANCODE_ESCAPE) oi.esc_pressed = true;
                else if (e.key.scancode == SDL_SCANCODE_F1) oi.f1_pressed = true;
            }
            break;

        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP: {
            const bool down = e.gbutton.down != 0;
            switch (e.gbutton.button) {
                case SDL_GAMEPAD_BUTTON_GUIDE:
                    if (down && toggles_allowed) oi.guide_pressed = true;
                    break;
                case SDL_GAMEPAD_BUTTON_BACK:
                    oi.select_held = down;
                    break;
                case SDL_GAMEPAD_BUTTON_START:
                    oi.start_held = down;
                    break;
                default:
                    break;
            }
            break;
        }

        default:
            break;
    }
}

bool feed_mapper_event(InputMapper& mapper, const SDL_Event& e) {
    if (mapper.capturing() &&
        e.type == SDL_EVENT_KEY_DOWN &&
        !e.key.repeat &&
        e.key.scancode == SDL_SCANCODE_ESCAPE) {
        mapper.cancel_capture();
        return false;
    }
    mapper.on_event(e);
    return true;
}

namespace {

SettingsResult video_window_items(SettingsContext& ctx) {
    VideoConfig& v = ctx.cfg->video;
    SettingsResult result = SettingsResult::None;

    int mode = static_cast<int>(v.window_mode);
    if (ImGui::Combo("Window mode", &mode, "Windowed\0Borderless\0Fullscreen\0")) {
        v.window_mode = static_cast<WindowMode>(mode);
        result = persist(ctx);
    }

    int w = v.width;
    const bool w_enter = ImGui::InputInt("Width", &w, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue);
    if (w_enter || ImGui::IsItemDeactivatedAfterEdit())
        result = set_video_size(ctx, w, v.height);

    int h = v.height;
    const bool h_enter = ImGui::InputInt("Height", &h, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue);
    if (h_enter || ImGui::IsItemDeactivatedAfterEdit())
        result = set_video_size(ctx, v.width, h);

    if (ImGui::Checkbox("VSync", &v.vsync))
        result = persist(ctx);

    ImGui::Separator();

    int layout = static_cast<int>(v.layout);
    if (ImGui::Combo("Screen layout", &layout, "Vertical\0Side\0Large + small\0Top only\0")) {
        v.layout = static_cast<ScreenLayout>(layout);
        result = persist(ctx);
    }

    return result;
}

bool video_render_items(SettingsContext& ctx) {
    bool changed = false;
    const bool off = !ctx.caps.rendering;

    ImGui::BeginDisabled(off);
    if (ImGui::SliderInt("Scale", &ctx.cfg->video.scale, 1, 8, "%dx")) {
        if (!off) changed = true;
    }
    if (off && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Available once rendering is implemented");
    ImGui::EndDisabled();

    ImGui::BeginDisabled(off);
    int filter = static_cast<int>(ctx.cfg->video.filter);
    if (ImGui::Combo("Filter", &filter, "Nearest\0Linear\0")) {
        if (!off) changed = true;
        ctx.cfg->video.filter = static_cast<Filter>(filter);
    }
    if (off && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Available once rendering is implemented");
    ImGui::EndDisabled();

    return changed;
}

bool audio_items(SettingsContext& ctx) {
    AudioConfig& a = ctx.cfg->audio;
    const bool off = !ctx.caps.audio;

    if (off) ImGui::TextDisabled("Available once audio is implemented");

    ImGui::BeginDisabled(off);
    bool changed = false;
    changed |= ImGui::SliderInt("Master", &a.master, 0, 100, "%d%%");
    changed |= ImGui::SliderInt("Music", &a.music, 0, 100, "%d%%");
    changed |= ImGui::SliderInt("Voice", &a.voice, 0, 100, "%d%%");
    changed |= ImGui::SliderInt("Effects", &a.sfx, 0, 100, "%d%%");
    ImGui::EndDisabled();

    if (off) changed = false;
    return changed;
}

void draw_bind_row(SettingsContext& ctx, Btn b, const char* name) {
    ImGui::PushID(static_cast<int>(b));
    ImGui::TextUnformatted(name);
    ImGui::SameLine(120.0f);

    const std::string label = binding_label(ctx.input->bindings(), name, b, ctx.input->active_device(), ctx.cfg->input.button_layout);
    ImGui::TextUnformatted(label.c_str());
    ImGui::SameLine(220.0f);

    const bool disabled = ctx.input->capturing();
    if (disabled) ImGui::BeginDisabled();
    if (ImGui::Button("Rebind")) ctx.input->begin_capture(b);
    if (disabled) ImGui::EndDisabled();

    ImGui::PopID();
}

SettingsResult draw_controls_tab(SettingsContext& ctx) {
    bool changed = false;

    if (ctx.input->capturing())
        ImGui::TextWrapped("Press a key or controller button to bind it. One key, one action.");

    static const std::pair<Btn, const char*> kRows[] = {
        { Btn::A, "A" },      { Btn::B, "B" },      { Btn::Select, "Select" },
        { Btn::Start, "Start" }, { Btn::Right, "Right" }, { Btn::Left, "Left" },
        { Btn::Up, "Up" },    { Btn::Down, "Down" },{ Btn::R, "R" },
        { Btn::L, "L" },      { Btn::X, "X" },      { Btn::Y, "Y" },
    };
    for (const auto& [b, name] : kRows)
        draw_bind_row(ctx, b, name);

    if (!ctx.input->capturing()) {
        const InputConfig& eff = ctx.input->bindings();
        if (eff.keyboard != ctx.cfg->input.keyboard || eff.gamepad != ctx.cfg->input.gamepad) {
            ctx.cfg->input.keyboard = eff.keyboard;
            ctx.cfg->input.gamepad  = eff.gamepad;
            changed = true;
        }
    }

    int sel = static_cast<int>(ctx.cfg->input.button_layout);
    if (ImGui::Combo("Button layout", &sel, "Positional\0By name\0")) {
        ctx.cfg->input.button_layout = static_cast<ButtonLayout>(sel);
        changed = true;
    }

    double min0 = 0.0, max0 = 0.9;
    if (ImGui::SliderScalar("Deadzone", ImGuiDataType_Double, &ctx.cfg->input.deadzone, &min0, &max0, "%.2f"))
        changed = true;

    double min1 = 0.1, max1 = 5.0;
    if (ImGui::SliderScalar("Cursor speed", ImGuiDataType_Double, &ctx.cfg->input.cursor_speed, &min1, &max1, "%.2f"))
        changed = true;

    ImGui::Separator();
    const InputState st = ctx.input->raw_state();
    ImGui::Text("Live input: buttons 0x%04X  circle %d, %d", st.buttons, st.circle_x, st.circle_y);

    if (ImGui::Button("Reset controls")) {
        ctx.cfg->input = InputConfig{};
        changed = true;
    }

    if (changed) {
        ctx.input->set_bindings(ctx.cfg->input);
        return persist(ctx);
    }
    return SettingsResult::None;
}

SettingsResult draw_language_tab(SettingsContext& ctx) {
    ImGui::TextWrapped("English uses the English patch; Japanese is the original game. Changing it sets the game up again from the launcher.");

    int sel = static_cast<int>(ctx.cfg->game.variant);
    if (ImGui::Combo("Game language", &sel, "English (patch)\0Japanese (original)\0"))
        return set_game_variant(ctx, static_cast<GameVariant>(sel));

    return SettingsResult::None;
}

void draw_system_tab(const SettingsContext& ctx) {
    ImGui::TextUnformatted(ctx.in_game ? "Running: in game" : "Running: launcher");
    ImGui::TextWrapped("Config file: %s", fab::path_to_utf8(ctx.config_file).c_str());
    ImGui::TextDisabled("Changes apply on save. Language changes need a restart.");
}

void draw_about_tab(const SettingsContext& ctx) {
    ImGui::TextWrapped("FabStyle port — MIT License. Runs with the Zakuro emulator by fearkov (MIT). Not affiliated with the rights holders. No game data included.");
    ImGui::TextWrapped("English translation by No-Check9467 — https://github.com/No-Check9467/FabStyle-English");
    ImGui::Separator();
    ImGui::TextUnformatted("Third-party notices");
    const std::string notices = third_party_text(ctx.notices_dir);
    ImGui::BeginChild("notices", ImVec2(0, 0), ImGuiChildFlags_Borders);
    ImGui::TextWrapped("%s", notices.c_str());
    ImGui::EndChild();
}

}  // namespace

SettingsResult draw_settings(SettingsContext& ctx) {
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        SettingsResult result = SettingsResult::None;

        static const char* names[] = {"Video", "Controls", "Audio", "Language", "System", "About"};
        for (int i = 0; i < 6; ++i) {
            const SettingsTab t = static_cast<SettingsTab>(i);
            if (i > 0) ImGui::SameLine();
            if (ImGui::RadioButton(names[i], ctx.tab == t)) ctx.tab = t;
        }
        ImGui::Separator();

        switch (ctx.tab) {
            case SettingsTab::Video: {
                SettingsResult r = video_window_items(ctx);
                const bool b = video_render_items(ctx);
                if (b && r == SettingsResult::None) r = persist(ctx);
                if (r != SettingsResult::None) result = r;
                break;
            }
            case SettingsTab::Controls: {
                if (!ctx.in_game) {  // the game runs in Zakuro, which has its own bindings
                    ImGui::TextWrapped("Keys and controllers are set in Zakuro's menu: press Esc while you play.");
                    break;
                }
                SettingsResult r = draw_controls_tab(ctx);
                if (r != SettingsResult::None) result = r;
                break;
            }
            case SettingsTab::Audio: {
                if (!ctx.in_game) {
                    ImGui::TextWrapped("Sound is set in Zakuro's menu: press Esc while you play.");
                    break;
                }
                if (audio_items(ctx)) result = persist(ctx);
                break;
            }
            case SettingsTab::Language: {
                SettingsResult r = draw_language_tab(ctx);
                if (r != SettingsResult::None) result = r;
                break;
            }
            case SettingsTab::System: {
                draw_system_tab(ctx);
                break;
            }
            case SettingsTab::About: {
                draw_about_tab(ctx);
                break;
            }
        }

        ImGui::Separator();
        if (ImGui::Button("Close")) result = SettingsResult::Closed;

        ImGui::End();
        return result;
    }
    ImGui::End();
    return SettingsResult::None;
}

}  // namespace fab
