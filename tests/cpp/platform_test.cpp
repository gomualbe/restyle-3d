#include "doctest/doctest.h"
#include "platform/paths.hpp"
#include "platform/config.hpp"

#include <filesystem>
#include <optional>
#include <fstream>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

namespace {

fs::path scratch(const std::string& name) {
    fs::path p = fs::temp_directory_path() / ("fab_platform_test_" + name);
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p);
    return p;
}

std::string read_all(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void write_all(const fs::path& p, const std::string& s) {
    std::ofstream f(p, std::ios::binary);
    f << s;
}

}  // namespace

TEST_CASE("data_dirs_portable_when_marker_present") {
    fs::path exe_dir = scratch("portable") / "bin";
    fs::create_directories(exe_dir);
    write_all(exe_dir / "portable.txt", "");

    // The portable marker wins even when an APPDATA override is supplied.
    auto d = fab::resolve_data_dirs(exe_dir, scratch("portable_appdata"));
    fs::path root = exe_dir / "data";
    CHECK(d.root == root);
    CHECK(d.assets == root / "assets");
    CHECK(d.mods == root / "mods");
    CHECK(d.cache == root / "cache");
    CHECK(d.logs == root / "logs");
    CHECK(d.saves == root / "saves");
    CHECK(d.config_file == root / "config.ini");
    CHECK(fs::is_directory(d.assets));
    CHECK(fs::is_directory(d.mods));
    CHECK(fs::is_directory(d.cache));
    CHECK(fs::is_directory(d.logs));
    CHECK(fs::is_directory(d.saves));
}

TEST_CASE("data_dirs_appdata_otherwise") {
    fs::path exe_dir = scratch("appdata") / "bin";
    fs::create_directories(exe_dir);
    fs::path base = scratch("appdata_base");

    auto d = fab::resolve_data_dirs(exe_dir, base);
#ifdef _WIN32
    fs::path root = base / "FabStyle";
#else
    fs::path root = base / "fabstyle";
#endif
    CHECK(d.root == root);
    CHECK(d.assets == root / "assets");
    CHECK(d.mods == root / "mods");
    CHECK(d.config_file == root / "config.ini");
    CHECK(fs::is_directory(d.mods));
    CHECK(fs::is_directory(d.saves));
    CHECK_FALSE(fs::exists(exe_dir / "data"));
}

TEST_CASE("data_dirs_handle_unicode_and_spaces") {
    fs::path exe_dir = scratch("unicode") / L"Niccol\u00F2 FabStyle 0.1" / L"bin";
    fs::create_directories(exe_dir);
    write_all(exe_dir / "portable.txt", "");

    auto d = fab::resolve_data_dirs(exe_dir, std::nullopt);
    CHECK(d.root == exe_dir / "data");
    CHECK(fs::is_directory(d.saves));

    fs::path base = scratch("unicode_base") / L"C:\u00E0 b d";
    fs::create_directories(base);
    fs::path exe2 = scratch("unicode_exe") / L"ex \u00F1" / L"bin";
    fs::create_directories(exe2);
    auto d2 = fab::resolve_data_dirs(exe2, base);
    CHECK(d2.root.parent_path() == base);
    CHECK(fs::is_directory(d2.logs));
}

TEST_CASE("config_roundtrip_preserves_all_fields") {
    fab::Config in;
    in.video.scale = 5;
    in.video.window_mode = fab::WindowMode::Fullscreen;
    in.video.width = 1920;
    in.video.height = 1080;
    in.video.vsync = false;
    in.video.layout = fab::ScreenLayout::LargeSmall;
    in.video.filter = fab::Filter::Nearest;
    in.input.button_layout = fab::ButtonLayout::ByName;
    in.input.deadzone = 0.35;
    in.input.cursor_speed = 2.5;
    in.input.touch_button = "left_stick_press";
    in.input.keyboard = {{"a_button", "Z"}, {"start", "Enter"}};
    in.input.gamepad = {{"a_button", "A"}};
    in.audio.master = 10;
    in.audio.music = 20;
    in.audio.voice = 30;
    in.audio.sfx = 40;
    in.game.variant = fab::GameVariant::Jp;

    fs::path p = scratch("roundtrip") / "config.ini";
    REQUIRE(fab::save_config(p, in));
    CHECK(read_all(p).find("[input.keyboard]") != std::string::npos);
    CHECK(read_all(p).find("[input.gamepad]") != std::string::npos);

    fab::Config out;
    REQUIRE(fab::load_config(p, out));
    CHECK(out.video.scale == 5);
    CHECK(out.video.window_mode == fab::WindowMode::Fullscreen);
    CHECK(out.video.width == 1920);
    CHECK(out.video.height == 1080);
    CHECK(out.video.vsync == false);
    CHECK(out.video.layout == fab::ScreenLayout::LargeSmall);
    CHECK(out.video.filter == fab::Filter::Nearest);
    CHECK(out.input.button_layout == fab::ButtonLayout::ByName);
    CHECK(out.input.deadzone == doctest::Approx(0.35));
    CHECK(out.input.cursor_speed == doctest::Approx(2.5));
    CHECK(out.input.touch_button == "left_stick_press");
    CHECK(out.input.keyboard == in.input.keyboard);
    CHECK(out.input.gamepad == in.input.gamepad);
    CHECK(out.audio.master == 10);
    CHECK(out.audio.music == 20);
    CHECK(out.audio.voice == 30);
    CHECK(out.audio.sfx == 40);
    CHECK(out.game.variant == fab::GameVariant::Jp);
}

TEST_CASE("every language is kept in the config file under its code") {
    for (int i = 0; i < fab::kVariantCount; ++i) {
        fab::Config in, out;
        in.game.variant = static_cast<fab::GameVariant>(i);
        fs::path p = scratch("language") / "config.ini";
        REQUIRE(fab::save_config(p, in));
        CHECK(read_all(p).find(std::string("variant = ") + fab::kVariantNames[i].code) != std::string::npos);
        REQUIRE(fab::load_config(p, out));
        CHECK(out.game.variant == in.game.variant);
    }
}

TEST_CASE("config_clamps_out_of_range") {
    fs::path p = scratch("clamp") / "config.ini";
    write_all(p,
              "[video]\n"
              "scale = 99\n"
              "window_mode = bogus\n"
              "[input]\n"
              "deadzone = 5\n"
              "cursor_speed = 0.01\n"
              "[audio]\n"
              "master = 250\n"
              "sfx = -4\n"
              "[nonsense]\n"
              "foo = bar\n"
              "[game]\n"
              "variant = xx\n");
    fab::Config c;
    REQUIRE(fab::load_config(p, c));
    CHECK(c.video.scale == 8);
    CHECK(c.video.window_mode == fab::WindowMode::Windowed);  // invalid enum -> default
    CHECK(c.input.deadzone == doctest::Approx(0.9));
    CHECK(c.input.cursor_speed == doctest::Approx(0.1));
    CHECK(c.audio.master == 100);
    CHECK(c.audio.sfx == 0);
    CHECK(c.game.variant == fab::GameVariant::En);  // invalid enum -> default
}

TEST_CASE("config_missing_file_gives_defaults") {
    fab::Config c;
    REQUIRE(fab::load_config(scratch("missing") / "nope.ini", c));
    CHECK(c.video.scale == 2);
    CHECK(c.video.window_mode == fab::WindowMode::Windowed);
    CHECK(c.video.width == 1200);
    CHECK(c.video.height == 720);
    CHECK(c.video.vsync == true);
    CHECK(c.video.layout == fab::ScreenLayout::Vertical);
    CHECK(c.video.filter == fab::Filter::Linear);
    CHECK(c.input.button_layout == fab::ButtonLayout::Positional);
    CHECK(c.input.deadzone == doctest::Approx(0.2));
    CHECK(c.input.cursor_speed == doctest::Approx(1.0));
    CHECK(c.input.touch_button == "right_stick_press");
    CHECK(c.input.keyboard.empty());
    CHECK(c.input.gamepad.empty());
    CHECK(c.audio.master == 80);
    CHECK(c.audio.music == 80);
    CHECK(c.audio.voice == 80);
    CHECK(c.audio.sfx == 80);
    CHECK(c.game.variant == fab::GameVariant::En);
}

TEST_CASE("config_save_is_atomic") {
    // Case 1: target directory does not exist -> false, nothing created.
    fs::path missing_dir = scratch("atomic_nodir") / "absent";
    fs::path p1 = missing_dir / "config.ini";
    CHECK_FALSE(fab::save_config(p1, fab::Config{}));
    CHECK_FALSE(fs::exists(p1));
    CHECK_FALSE(fs::exists(fs::path(p1).concat(".tmp")));

    // Case 2: existing read-only target -> rename fails -> false, old content kept,
    // no leftover .tmp file.
    fs::path dir = scratch("atomic_ro");
    fs::path p2 = dir / "config.ini";
    write_all(p2, "[video]\nscale = 3\n");
    fs::permissions(p2, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                    fs::perm_options::remove);
    fab::Config changed;
    changed.video.scale = 6;
    bool ok = fab::save_config(p2, changed);
    // restore so the scratch dir can be cleaned up next run
    fs::permissions(p2, fs::perms::owner_write, fs::perm_options::add);
    CHECK_FALSE(ok);
    CHECK(read_all(p2) == "[video]\nscale = 3\n");
    CHECK_FALSE(fs::exists(fs::path(p2).concat(".tmp")));
}

TEST_CASE("data_dirs_for_root_fills_and_creates_all") {
    fs::path root = scratch("for_root") / "custom data";
    auto d = fab::data_dirs_for_root(root);
    CHECK(d.root == root);
    CHECK(d.assets == root / "assets");
    CHECK(d.mods == root / "mods");
    CHECK(d.cache == root / "cache");
    CHECK(d.logs == root / "logs");
    CHECK(d.saves == root / "saves");
    CHECK(d.config_file == root / "config.ini");
    CHECK(fs::is_directory(d.assets));
    CHECK(fs::is_directory(d.mods));
    CHECK(fs::is_directory(d.cache));
    CHECK(fs::is_directory(d.logs));
    CHECK(fs::is_directory(d.saves));
}

TEST_CASE("code_path_explicit_wins") {
    auto dir = scratch("code_explicit");
    write_all(dir / "code.bin", "a");
    CHECK(fab::resolve_code_path(dir, fs::path("x/override.bin"), fs::path("fb/code.bin")) ==
          fs::path("x/override.bin"));
}

TEST_CASE("code_path_exe_dir_when_present") {
    auto dir = scratch("code_exedir");
    write_all(dir / "code.bin", "a");
    CHECK(fab::resolve_code_path(dir, std::nullopt, fs::path("fb/code.bin")) == dir / "code.bin");
}

TEST_CASE("code_path_falls_back_when_no_exe_dir_code") {
    auto dir = scratch("code_fallback");
    CHECK(fab::resolve_code_path(dir, std::nullopt, fs::path("fb/code.bin")) ==
          fs::path("fb/code.bin"));
}

TEST_CASE("system_language_is_japanese_for_both_variants")
{
    CHECK(fab::system_language_for(fab::GameVariant::Jp) == 0);
    CHECK(fab::system_language_for(fab::GameVariant::En) == 0);
}
