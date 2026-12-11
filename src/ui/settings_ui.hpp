#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "game/guest.hpp"
#include "game/input.hpp"
#include "platform/config.hpp"

namespace fab {

struct Capabilities {
    bool rendering = false;
    bool audio = false;
};

enum class SettingsTab { Video, Controls, Audio, Language, System, About };

struct SettingsContext {
    Config* cfg = nullptr;
    InputMapper* input = nullptr;
    bool in_game = false;
    Capabilities caps;
    std::filesystem::path config_file;  // written by persist()
    std::filesystem::path notices_dir;  // THIRD_PARTY_NOTICES.txt is looked up here
    SettingsTab tab = SettingsTab::Video;  // kept between frames, set by the tab bar
};

enum class SettingsResult { None, Applied, RestartRequired, Closed };

// Draws the overlay window (tab bar + current tab). Must be called between ImGui::NewFrame and Render.
SettingsResult draw_settings(SettingsContext& ctx);

// Ids of items whose capability is missing, e.g. "video.scale", "audio.master". Empty when all are on.
std::vector<std::string> disabled_item_ids(const SettingsContext& ctx);

// Saves *ctx.cfg to ctx.config_file. Returns Applied on success, None on failure.
SettingsResult persist(const SettingsContext& ctx);

// Sets the game language. A changed value is saved and returns RestartRequired; the same value returns None.
SettingsResult set_game_variant(SettingsContext& ctx, GameVariant v);

// Notice text from <dir>/THIRD_PARTY_NOTICES.txt, or "Third-party notices not found".
std::string third_party_text(const std::filesystem::path& dir);

// Open/close triggers for the overlay, from one frame of raw input.
struct OverlayInput {
    bool esc_pressed = false;
    bool f1_pressed = false;
    bool guide_pressed = false;
    bool select_held = false;
    bool start_held = false;
};

struct OverlayChord {
    double held = 0.0;      // seconds Select+Start have been held together
    bool fired = false;     // true after the chord fired, until released
};

// Returns true on the frame the overlay should toggle. Select+Start must be held 1.0 s.
bool overlay_toggle_requested(OverlayChord& chord, const OverlayInput& in, double dt_seconds);

// Pauses or resumes the guest to match the overlay state.
void set_overlay_guest_paused(GuestRunner& runner, bool open);

}  // namespace fab
