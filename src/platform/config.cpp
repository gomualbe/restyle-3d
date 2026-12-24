#include "platform/config.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <sstream>
#include <string>
#include <system_error>

namespace fab {

namespace {

using Ini = std::map<std::string, std::map<std::string, std::string>>;

template <class E>
struct EnumName {
    E value;
    const char* name;
};

const EnumName<WindowMode> kWindowModes[] = {
    {WindowMode::Windowed, "windowed"}, {WindowMode::Borderless, "borderless"},
    {WindowMode::Fullscreen, "fullscreen"}};
const EnumName<ScreenLayout> kLayouts[] = {
    {ScreenLayout::Vertical, "vertical"}, {ScreenLayout::Side, "side"},
    {ScreenLayout::LargeSmall, "large_small"}, {ScreenLayout::TopOnly, "top_only"}};
const EnumName<Filter> kFilters[] = {{Filter::Nearest, "nearest"}, {Filter::Linear, "linear"}};
const EnumName<ButtonLayout> kButtonLayouts[] = {
    {ButtonLayout::Positional, "positional"}, {ButtonLayout::ByName, "by_name"}};
const EnumName<GameVariant> kVariants[] = {
    {GameVariant::En, "en"}, {GameVariant::De, "de"}, {GameVariant::Es, "es"}, {GameVariant::Fr, "fr"},
    {GameVariant::It, "it"}, {GameVariant::Pt, "pt"}, {GameVariant::Jp, "jp"}};

template <class E, std::size_t N>
const char* enum_name(const EnumName<E> (&tab)[N], E v) {
    for (const auto& e : tab) {
        if (e.value == v) return e.name;
    }
    return "";
}

// Returns false (and leaves out untouched) when the string is not a known name.
template <class E, std::size_t N>
bool enum_parse(const EnumName<E> (&tab)[N], const std::string& s, E& out) {
    for (const auto& e : tab) {
        if (s == e.name) {
            out = e.value;
            return true;
        }
    }
    return false;
}

std::string trim(const std::string& s) {
    auto a = s.find_first_not_of(" \t");
    if (a == std::string::npos) return std::string();
    auto z = s.find_last_not_of(" \t");
    return s.substr(a, z - a + 1);
}

// Value lookup; returns nullptr when section or key is absent.
const std::string* find_value(const Ini& ini, const char* section, const char* key) {
    auto s = ini.find(section);
    if (s == ini.end()) return nullptr;
    auto k = s->second.find(key);
    return k == s->second.end() ? nullptr : &k->second;
}

// Integer in [lo, hi]; unparsable -> def, out-of-range -> clamped.
int int_value(const Ini& ini, const char* sec, const char* key, int def, int lo, int hi) {
    const std::string* v = find_value(ini, sec, key);
    if (!v) return def;
    std::istringstream in(*v);
    in.imbue(std::locale::classic());
    long long x = 0;
    if (!(in >> x)) return def;
    return static_cast<int>(std::clamp<long long>(x, lo, hi));
}

// Double in [lo, hi]; unparsable -> def, out-of-range -> clamped.
double double_value(const Ini& ini, const char* sec, const char* key, double def, double lo, double hi) {
    const std::string* v = find_value(ini, sec, key);
    if (!v) return def;
    std::istringstream in(*v);
    in.imbue(std::locale::classic());
    double x = 0;
    if (!(in >> x)) return def;
    return std::clamp(x, lo, hi);
}

bool bool_value(const Ini& ini, const char* sec, const char* key, bool def) {
    const std::string* v = find_value(ini, sec, key);
    if (!v) return def;
    if (*v == "true" || *v == "1") return true;
    if (*v == "false" || *v == "0") return false;
    return def;
}

template <class E, std::size_t N>
E enum_value(const Ini& ini, const char* sec, const char* key, const EnumName<E> (&tab)[N], E def) {
    const std::string* v = find_value(ini, sec, key);
    E out = def;
    if (v && !enum_parse(tab, *v, out)) return def;
    return out;
}

std::string string_value(const Ini& ini, const char* sec, const char* key, const std::string& def) {
    const std::string* v = find_value(ini, sec, key);
    return v ? *v : def;
}

// Ini parse_ini(const std::string& text) — local LLM draft, reviewed (dead variable removed).
Ini parse_ini(const std::string& text) {
    Ini ini;
    std::string current;
    size_t start = 0;
    bool first = true;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        std::string line = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (first) {
            first = false;
            if (line.size() >= 3 && (unsigned char)line[0] == 0xEF &&
                (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF)
                line.erase(0, 3);
        }
        size_t b = line.find_first_not_of(" \t"), e = line.find_last_not_of(" \t");
        if (b == std::string::npos) { if (nl == std::string::npos) break; start = nl + 1; continue; }
        line = line.substr(b, e - b + 1);
        if (!line.empty() && (line[0] == ';' || line[0] == '#')) { if (nl == std::string::npos) break; start = nl + 1; continue; }
        if (line.front() == '[' && line.back() == ']' && line.size() > 2) {
            size_t ib = line.find_first_not_of(" \t", 1);
            size_t ie = line.find_last_not_of(" \t", line.size() - 2);
            current = (ib == std::string::npos || ie < ib) ? std::string() : line.substr(ib, ie - ib + 1);
        } else {
            size_t eq = line.find('=');
            if (eq != std::string::npos) {
                std::string k = trim(line.substr(0, eq));
                std::string v = trim(line.substr(eq + 1));
                if (!k.empty()) ini[current][k] = v;
            }
        }
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    return ini;
}

// std::string write_ini(const Config&) — local LLM draft, reviewed (stray no-op loop removed).
std::string write_ini(const Config& c) {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    auto d = [](double v) {
        std::ostringstream t;
        t.imbue(std::locale::classic());
        t << std::setprecision(9) << v;
        return t.str();
    };
    const char* vsync = c.video.vsync ? "true" : "false";
    os << "[video]\nscale = " << c.video.scale
       << "\nwindow_mode = " << enum_name(kWindowModes, c.video.window_mode)
       << "\nwidth = " << c.video.width
       << "\nheight = " << c.video.height
       << "\nvsync = " << vsync
       << "\nlayout = " << enum_name(kLayouts, c.video.layout)
       << "\nfilter = " << enum_name(kFilters, c.video.filter)
       << "\n\n[input]\nbutton_layout = " << enum_name(kButtonLayouts, c.input.button_layout)
       << "\ndeadzone = " << d(c.input.deadzone)
       << "\ncursor_speed = " << d(c.input.cursor_speed)
       << "\ntouch_button = " << c.input.touch_button
       << "\n\n[audio]\nmaster = " << c.audio.master
       << "\nmusic = " << c.audio.music
       << "\nvoice = " << c.audio.voice
       << "\nsfx = " << c.audio.sfx
       << "\n\n[game]\nvariant = " << enum_name(kVariants, c.game.variant)
       << "\nrom = " << c.game.rom << '\n';
    os << "\n[input.keyboard]";
    for (const auto& kv : c.input.keyboard) os << '\n' << kv.first << " = " << kv.second;
    os << "\n\n[input.gamepad]";
    for (const auto& kv : c.input.gamepad) os << '\n' << kv.first << " = " << kv.second;
    os << '\n';
    return os.str();
}

// void apply_ini(const Ini&, Config&) — local LLM draft, reviewed.
void apply_ini(const Ini& ini, Config& c) {
    c.video.scale       = int_value(ini, "video", "scale", c.video.scale, 1, 8);
    c.video.window_mode = enum_value(ini, "video", "window_mode", kWindowModes, c.video.window_mode);
    c.video.width       = int_value(ini, "video", "width", c.video.width, 1, 16384);
    c.video.height      = int_value(ini, "video", "height", c.video.height, 1, 16384);
    c.video.vsync       = bool_value(ini, "video", "vsync", c.video.vsync);
    c.video.layout      = enum_value(ini, "video", "layout", kLayouts, c.video.layout);
    c.video.filter      = enum_value(ini, "video", "filter", kFilters, c.video.filter);

    c.input.button_layout = enum_value(ini, "input", "button_layout", kButtonLayouts, c.input.button_layout);
    c.input.deadzone      = double_value(ini, "input", "deadzone", c.input.deadzone, 0.0, 0.9);
    c.input.cursor_speed  = double_value(ini, "input", "cursor_speed", c.input.cursor_speed, 0.1, 5.0);
    c.input.touch_button  = string_value(ini, "input", "touch_button", c.input.touch_button);

    c.audio.master = int_value(ini, "audio", "master", c.audio.master, 0, 100);
    c.audio.music  = int_value(ini, "audio", "music", c.audio.music, 0, 100);
    c.audio.voice  = int_value(ini, "audio", "voice", c.audio.voice, 0, 100);
    c.audio.sfx    = int_value(ini, "audio", "sfx", c.audio.sfx, 0, 100);

    c.game.variant = enum_value(ini, "game", "variant", kVariants, c.game.variant);
    c.game.rom     = string_value(ini, "game", "rom", c.game.rom);

    if (auto it = ini.find("input.keyboard"); it != ini.end()) c.input.keyboard = it->second;
    if (auto it = ini.find("input.gamepad"); it != ini.end()) c.input.gamepad = it->second;
}

}  // namespace

bool load_config(const std::filesystem::path& path, Config& out) {
    out = Config{};
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return true;  // missing file -> defaults
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream text;
    text << in.rdbuf();
    apply_ini(parse_ini(text.str()), out);
    return true;
}

bool save_config(const std::filesystem::path& path, const Config& cfg) {
    namespace fs = std::filesystem;
    fs::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << write_ini(cfg);
        out.close();
        if (out.fail()) {
            std::error_code ec;
            fs::remove(tmp, ec);
            return false;
        }
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);  // replaces an existing target on Windows
    if (ec) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

}  // namespace fab
