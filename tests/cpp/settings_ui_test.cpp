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

using namespace fab;

namespace {
SDL_Event settings_key_event(SDL_Scancode sc, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.scancode = sc;
    e.key.down = down;
    e.key.repeat = false;
    e.key.which = 1;
    return e;
}
}  // namespace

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

TEST_CASE("video_size_edit_is_stored_and_saved") {
    std::error_code ec;
    std::filesystem::path p = std::filesystem::temp_directory_path() / "fab_video_size_saved.ini";
    std::filesystem::remove(p, ec);

    fab::Config cfg;
    fab::SettingsContext ctx;
    ctx.cfg = &cfg;
    ctx.config_file = p;

    CHECK(fab::set_video_size(ctx, 1280, 720) == fab::SettingsResult::Applied);
    CHECK(cfg.video.width == 1280);
    CHECK(cfg.video.height == 720);

    fab::Config loaded;
    CHECK(fab::load_config(p, loaded));
    CHECK(loaded.video.width == 1280);
    CHECK(loaded.video.height == 720);

    CHECK(fab::set_video_size(ctx, 10, 10) == fab::SettingsResult::Applied);
    CHECK(cfg.video.width == 320);
    CHECK(cfg.video.height == 240);

    std::filesystem::remove(p, ec);
}

TEST_CASE("binding_label_shows_rebound_key") {
    InputMapper m;  // defaults: action "A" bound to key "L"

    CHECK(binding_label(m.bindings(), "A", Btn::A, Device::Keyboard, ButtonLayout::Positional) == std::string("L"));

    m.begin_capture(Btn::A);
    CHECK(m.capturing());

    SDL_Event e = settings_key_event(SDL_SCANCODE_J, true);
    feed_mapper_event(m, e);
    CHECK_FALSE(m.capturing());

    CHECK(binding_label(m.bindings(), "A", Btn::A, Device::Keyboard, ButtonLayout::Positional) == std::string("J"));
}

TEST_CASE("guest_input_neutral_while_overlay_open") {
    fab::InputMapper m;
    const uint32_t a_bit = 1u << fab::hid_bit(fab::Btn::A);

    // Baseline: the default binding for "A" is SDL_SCANCODE_L.
    m.on_event(settings_key_event(SDL_SCANCODE_L, true));
    CHECK((m.state().buttons & a_bit) != 0);

    // Opening the overlay suppresses guest input and clears held keys.
    m.set_suppressed(true);
    CHECK(m.suppressed());
    CHECK(m.state().buttons == 0u);
    CHECK((m.raw_state().buttons & a_bit) == 0u);

    // While suppressed, raw still tracks the key but guest state stays neutral.
    m.on_event(settings_key_event(SDL_SCANCODE_L, true));
    CHECK(m.state().buttons == 0u);
    CHECK((m.raw_state().buttons & a_bit) != 0u);

    // Releasing before closing leaves no stale press behind.
    m.on_event(settings_key_event(SDL_SCANCODE_L, false));
    m.set_suppressed(false);
    CHECK(m.state().buttons == 0u);

    // Input works again once the overlay is closed.
    m.on_event(settings_key_event(SDL_SCANCODE_L, true));
    CHECK((m.state().buttons & a_bit) != 0u);
}

TEST_CASE("overlay_toggle_keys_ignored_while_capturing_or_typing") {
    SDL_Event esc = settings_key_event(SDL_SCANCODE_ESCAPE, true);

    SUBCASE("esc ignored while capturing") {
        fab::OverlayInput oi;
        fab::overlay_track_event(esc, oi, true, false);
        CHECK_FALSE(oi.esc_pressed);
    }

    SUBCASE("esc ignored while text input active") {
        fab::OverlayInput oi2;
        fab::overlay_track_event(esc, oi2, false, true);
        CHECK_FALSE(oi2.esc_pressed);
    }

    SUBCASE("f1 ignored while capturing") {
        fab::OverlayInput oi3;
        fab::overlay_track_event(settings_key_event(SDL_SCANCODE_F1, true), oi3, true, false);
        CHECK_FALSE(oi3.f1_pressed);
    }

    SUBCASE("esc tracked when idle") {
        fab::OverlayInput oi4;
        fab::overlay_track_event(esc, oi4, false, false);
        CHECK(oi4.esc_pressed);
    }

    SUBCASE("f1 tracked when idle") {
        fab::OverlayInput oi5;
        fab::overlay_track_event(settings_key_event(SDL_SCANCODE_F1, true), oi5, false, false);
        CHECK(oi5.f1_pressed);
    }
}

TEST_CASE("escape_cancels_capture_instead_of_binding") {
    fab::InputMapper m;
    const std::string before =
        m.bindings().keyboard.count("A") ? m.bindings().keyboard.at("A") : std::string();

    m.begin_capture(fab::Btn::A);
    CHECK(m.capturing());

    CHECK_FALSE(fab::feed_mapper_event(m, settings_key_event(SDL_SCANCODE_ESCAPE, true)));

    CHECK_FALSE(m.capturing());
    CHECK(m.bindings().keyboard.at("A") == before);
}

namespace {

SDL_Event settings_pad_button_event(SDL_JoystickID id, SDL_GamepadButton b, bool down)
{
    SDL_Event e{};
    if (down) {
        e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    } else {
        e.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
    }
    e.gbutton.which = id;
    e.gbutton.button = static_cast<Uint8>(b);
    e.gbutton.down = down;
    return e;
}

}  // namespace

TEST_CASE("binding_label_shows_pad_rebind")
{
    InputMapper m;

    m.begin_capture(Btn::A);
    CHECK(m.capturing());

    feed_mapper_event(m, settings_pad_button_event(1, SDL_GAMEPAD_BUTTON_NORTH, true));
    CHECK_FALSE(m.capturing());

    CHECK(binding_label(m.bindings(), "A", Btn::A, Device::Xbox, ButtonLayout::Positional) == std::string("Y"));
    CHECK(binding_label(m.bindings(), "A", Btn::A, Device::PlayStation, ButtonLayout::Positional) == std::string("Triangle"));
}
