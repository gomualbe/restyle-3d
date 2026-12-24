#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

namespace fab {

enum class WindowMode { Windowed, Borderless, Fullscreen };
enum class ScreenLayout { Vertical, Side, LargeSmall, TopOnly };
enum class Filter { Nearest, Linear };
enum class ButtonLayout { Positional, ByName };
enum class GameVariant { En, De, Es, Fr, It, Pt, Jp };

struct VariantName {
    const char* code;  // in the config file, and what "prepare --language" takes
    const char* name;  // in the lists of the launcher and the settings
};
// One entry per GameVariant, in the enum's order.
inline constexpr VariantName kVariantNames[] = {
    {"en", "English"},  {"de", "Deutsch"},    {"es", "Espa\u00f1ol"},           {"fr", "Fran\u00e7ais"},
    {"it", "Italiano"}, {"pt", "Portugu\u00eas (Brasil)"}, {"jp", "Japanese (original)"}};
inline constexpr int kVariantCount = static_cast<int>(sizeof(kVariantNames) / sizeof(kVariantNames[0]));

inline const VariantName& variant_entry(GameVariant v) { return kVariantNames[static_cast<int>(v)]; }

// Every variant reports Japanese (0): this is a Japanese-only release and the translations replace its text.
inline uint8_t system_language_for(GameVariant variant)
{
    (void)variant;
    return 0; // CONFIG_LANGUAGE_JPN
}

struct VideoConfig {
    int scale = 2;                                 // 1..8
    WindowMode window_mode = WindowMode::Windowed;
    int width = 1200;
    int height = 720;
    bool vsync = true;
    ScreenLayout layout = ScreenLayout::Vertical;
    Filter filter = Filter::Linear;
};

struct InputConfig {
    ButtonLayout button_layout = ButtonLayout::Positional;
    double deadzone = 0.2;                         // 0..0.9
    double cursor_speed = 1.0;                     // 0.1..5
    std::string touch_button = "right_stick_press";
    std::map<std::string, std::string> keyboard;   // action -> key name (defaults: Task 4)
    std::map<std::string, std::string> gamepad;    // action -> button name (defaults: Task 4)
};

struct AudioConfig {
    int master = 80;  // 0..100
    int music = 80;
    int voice = 80;
    int sfx = 80;
};

struct GameConfig {
    GameVariant variant = GameVariant::En;
    std::string rom;  // UTF-8 path of the player's dump; empty until chosen
};

struct Config {
    VideoConfig video;
    InputConfig input;
    AudioConfig audio;
    GameConfig game;
};

// Missing file -> defaults, returns true. Returns false only if the file exists but cannot be read.
// Unknown keys and sections are ignored; out-of-range numbers are clamped; bad enums/numbers -> default.
bool load_config(const std::filesystem::path& path, Config& out);

// Writes <path>.tmp then renames over <path>. Returns false (and removes the .tmp) on failure.
bool save_config(const std::filesystem::path& path, const Config& cfg);

}  // namespace fab
