#include "doctest/doctest.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "imgui.h"

#include "game/guest.hpp"
#include "game/input.hpp"
#include "platform/config.hpp"
#include "ui/glyphs.hpp"
#include "ui/settings_ui.hpp"

TEST_CASE("glyph_face_names") {
    CHECK(std::string(fab::glyph_for(fab::Btn::A, fab::Device::Xbox, fab::ButtonLayout::Positional)) == "B");
    CHECK(std::string(fab::glyph_for(fab::Btn::Y, fab::Device::Xbox, fab::ButtonLayout::Positional)) == "X");
    CHECK(std::string(fab::glyph_for(fab::Btn::A, fab::Device::PlayStation, fab::ButtonLayout::Positional)) == "Circle");
    CHECK(std::string(fab::glyph_for(fab::Btn::Y, fab::Device::PlayStation, fab::ButtonLayout::Positional)) == "Square");
    CHECK(std::string(fab::glyph_for(fab::Btn::A, fab::Device::Xbox, fab::ButtonLayout::ByName)) == "A");
    CHECK(std::string(fab::glyph_for(fab::Btn::Start, fab::Device::Keyboard, fab::ButtonLayout::ByName)) == "Return");
}

TEST_CASE("overlay_chord_select_start_hold") {
    fab::OverlayChord c;
    fab::OverlayInput in;

    // 1. hold both with dt 0.5: first call false, second (total 1.0) true
    in.select_held = true;
    in.start_held = true;
    CHECK(fab::overlay_toggle_requested(c, in, 0.5) == false);
    CHECK(fab::overlay_toggle_requested(c, in, 0.5) == true);

    // 2. third call with both still held returns false (fired only once)
    CHECK(fab::overlay_toggle_requested(c, in, 0.5) == false);

    // 3. release resets held and clears fired
    in.select_held = false;
    in.start_held = false;
    CHECK(fab::overlay_toggle_requested(c, in, 0.1) == false);
    CHECK(c.held == 0.0);
    CHECK(c.fired == false);

    // 4. Esc pressed alone toggles immediately with a fresh chord
    fab::OverlayChord c2;
    fab::OverlayInput esc_in;
    esc_in.esc_pressed = true;
    CHECK(fab::overlay_toggle_requested(c2, esc_in, 0.016) == true);
}

namespace {
int fab_tp_unique_suffix() {
    static int counter = 0;
    return ++counter;
}
}  // namespace

TEST_CASE("third_party_missing_file") {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / ("fab_tp_missing_" + std::to_string(fab_tp_unique_suffix()));

    CHECK_FALSE(std::filesystem::exists(dir));
    CHECK(fab::third_party_text(dir) == "Third-party notices not found");
}

TEST_CASE("third_party_reads_file") {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / ("fab_tp_present_" + std::to_string(fab_tp_unique_suffix()));

    std::filesystem::create_directories(dir);
    {
        std::ofstream out(dir / "THIRD_PARTY_NOTICES.txt", std::ios::binary);
        out << "MIT notices\nlib-x: BSD";
    }

    CHECK(fab::third_party_text(dir) == "MIT notices\nlib-x: BSD");

    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

TEST_CASE("disabled_items_when_capability_missing") {
    fab::SettingsContext ctx{};
    const std::vector<std::string> ids = fab::disabled_item_ids(ctx);

    CHECK(std::find(ids.begin(), ids.end(), "video.scale") != ids.end());
    CHECK(std::find(ids.begin(), ids.end(), "video.filter") != ids.end());
    CHECK(std::find(ids.begin(), ids.end(), "audio.master") != ids.end());
    CHECK(ids.size() == 6);
}

TEST_CASE("disabled_items_empty_when_enabled") {
    fab::SettingsContext ctx{};
    ctx.caps.rendering = true;
    ctx.caps.audio = true;

    CHECK(fab::disabled_item_ids(ctx).empty());
}

TEST_CASE("video_changes_apply_to_config_and_save") {
    std::error_code ec;
    std::filesystem::path p = std::filesystem::temp_directory_path() / "fab_video_changes_apply.ini";
    std::filesystem::remove(p, ec);

    fab::Config cfg;
    fab::SettingsContext ctx;
    ctx.cfg = &cfg;
    ctx.config_file = p;

    cfg.video.scale = 3;
    cfg.video.width = 800;
    cfg.video.height = 600;
    cfg.video.layout = fab::ScreenLayout::Side;
    cfg.video.vsync = false;

    CHECK(fab::persist(ctx) == fab::SettingsResult::Applied);

    fab::Config loaded;
    CHECK(fab::load_config(p, loaded));
    CHECK(loaded.video.width == 800);
    CHECK(loaded.video.height == 600);
    CHECK(loaded.video.scale == 3);
    CHECK(loaded.video.layout == fab::ScreenLayout::Side);
    CHECK(loaded.video.vsync == false);

    std::filesystem::remove(p, ec);
}

TEST_CASE("language_change_requests_restart") {
    std::error_code ec;
    std::filesystem::path p = std::filesystem::temp_directory_path() / "fab_language_change_requests_restart.ini";
    std::filesystem::remove(p, ec);

    fab::Config cfg;
    fab::SettingsContext ctx;
    ctx.cfg = &cfg;
    ctx.config_file = p;

    cfg.game.variant = fab::GameVariant::En;

    CHECK(fab::set_game_variant(ctx, fab::GameVariant::Jp) == fab::SettingsResult::RestartRequired);
    CHECK(cfg.game.variant == fab::GameVariant::Jp);
    CHECK(fab::set_game_variant(ctx, fab::GameVariant::Jp) == fab::SettingsResult::None);

    std::filesystem::remove(p, ec);
}

TEST_CASE("language_change_is_persisted") {
    std::error_code ec;
    std::filesystem::path p = std::filesystem::temp_directory_path() / "fab_language_change_is_persisted.ini";
    std::filesystem::remove(p, ec);

    fab::Config cfg;
    fab::SettingsContext ctx;
    ctx.cfg = &cfg;
    ctx.config_file = p;

    cfg.game.variant = fab::GameVariant::En;

    CHECK(fab::set_game_variant(ctx, fab::GameVariant::Jp) == fab::SettingsResult::RestartRequired);

    fab::Config loaded;
    CHECK(fab::load_config(p, loaded));
    CHECK(loaded.game.variant == fab::GameVariant::Jp);

    std::filesystem::remove(p, ec);
}

TEST_CASE("overlay_pauses_guest") {
    fab::GuestRunner runner;  // never started -> no thread
    fab::set_overlay_guest_paused(runner, true);
    CHECK(runner.paused());
    fab::set_overlay_guest_paused(runner, false);
    CHECK_FALSE(runner.paused());
}

TEST_CASE("settings_draw_headless_no_asserts") {
    fab::Config cfg;
    fab::InputMapper mapper(cfg.input);

    fab::SettingsContext ctx{};
    ctx.cfg = &cfg;
    ctx.input = &mapper;
    ctx.in_game = false;
    ctx.notices_dir = std::filesystem::temp_directory_path();
    ctx.config_file = std::filesystem::temp_directory_path() / "fab_headless_settings.ini";

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // no imgui.ini written into the working directory
    io.DisplaySize = ImVec2(1200.0f, 720.0f);
    io.DeltaTime = 1.0f / 60.0f;

    unsigned char* px = nullptr;
    int w = 0;
    int h = 0;
    io.Fonts->GetTexDataAsRGBA32(&px, &w, &h);
    CHECK(w > 0);
    CHECK(h > 0);

    for (int i = 0; i < 6; ++i) {
        ctx.tab = static_cast<fab::SettingsTab>(i);
        ImGui::NewFrame();
        fab::draw_settings(ctx);
        ImGui::Render();
        CHECK(ImGui::GetDrawData() != nullptr);
    }

    ImGui::DestroyContext();
}
