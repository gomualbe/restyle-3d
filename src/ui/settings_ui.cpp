#include "ui/settings_ui.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <utility>

#include "imgui.h"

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

namespace {

bool video_window_items(SettingsContext& ctx) {
    bool changed = false;
    VideoConfig& v = ctx.cfg->video;

    int mode = static_cast<int>(v.window_mode);
    if (ImGui::Combo("Window mode", &mode, "Windowed\0Borderless\0Fullscreen\0")) {
        v.window_mode = static_cast<WindowMode>(mode);
        changed = true;
    }

    if (ImGui::InputInt("Width", &v.width, 40, 160)) {
        const int clamped = std::clamp(v.width, 320, 7680);
        changed |= (clamped != v.width);
        v.width = clamped;
    }

    if (ImGui::InputInt("Height", &v.height, 30, 120)) {
        const int clamped = std::clamp(v.height, 240, 4320);
        changed |= (clamped != v.height);
        v.height = clamped;
    }

    if (ImGui::Checkbox("VSync", &v.vsync)) {
        changed = true;
    }

    ImGui::Separator();

    int layout = static_cast<int>(v.layout);
    if (ImGui::Combo("Screen layout", &layout, "Vertical\0Side\0Large + small\0Top only\0")) {
        v.layout = static_cast<ScreenLayout>(layout);
        changed = true;
    }

    return changed;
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

    ImGui::Text("%s", glyph_for(b, ctx.input->active_device(), ctx.cfg->input.button_layout));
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
    const InputState st = ctx.input->state();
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
    ImGui::TextWrapped("Language is set by the game variant. English uses the English patch; Japanese is the original game. Changing it restarts the game through the launcher.");

    int sel = static_cast<int>(ctx.cfg->game.variant);
    if (ImGui::Combo("Game language", &sel, "English (patch)\0Japanese (original)\0"))
        return set_game_variant(ctx, static_cast<GameVariant>(sel));

    return SettingsResult::None;
}

void draw_system_tab(const SettingsContext& ctx) {
    ImGui::TextUnformatted(ctx.in_game ? "Running: in game" : "Running: launcher");
    ImGui::TextWrapped("Config file: %s", ctx.config_file.string().c_str());
    ImGui::TextDisabled("Changes apply on save. Language changes need a restart.");
}

void draw_about_tab(const SettingsContext& ctx) {
    ImGui::TextWrapped("FabStyle native port — MIT License. Not affiliated with the rights holders. No game data included.");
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
                bool a = video_window_items(ctx);
                bool b = video_render_items(ctx);
                if (a || b) result = persist(ctx);
                break;
            }
            case SettingsTab::Controls: {
                SettingsResult r = draw_controls_tab(ctx);
                if (r != SettingsResult::None) result = r;
                break;
            }
            case SettingsTab::Audio: {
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
