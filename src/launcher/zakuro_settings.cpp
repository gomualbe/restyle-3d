// Written by qwen4-35b-a3b; newline-before-insert and the zakuro-appdata folder done by hand.
#include "launcher/zakuro_settings.hpp"

#include "platform/utf8path.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace fab {
namespace {

std::string_view trimmed(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
        s.remove_suffix(1);
    return s;
}

std::string_view line_ending(std::string_view line) {
    if (line.empty()) return {};
    if (line.back() == '\n') {
        if (line.size() >= 2 && line[line.size() - 2] == '\r') return line.substr(line.size() - 2);
        return line.substr(line.size() - 1);
    }
    return {};
}

std::string_view line_body(std::string_view line) {
    if (!line.empty() && line.back() == '\n') line.remove_suffix(1);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    return line;
}

bool is_key_line(std::string_view line, std::string_view key) {
    auto t = trimmed(line_body(line));
    if (t.size() <= key.size()) return false;
    if (t.substr(0, key.size()) != key) return false;
    auto rest = trimmed(t.substr(key.size()));
    return !rest.empty() && rest.front() == '=';
}

bool is_section_line(std::string_view line) {
    auto t = trimmed(line_body(line));
    return !t.empty() && t.front() == '[';
}

std::vector<std::string_view> split_lines(const std::string& text) {
    std::vector<std::string_view> lines;
    std::string_view sv{text};
    while (!sv.empty()) {
        auto pos = sv.find('\n');
        if (pos == std::string_view::npos) {
            lines.push_back(sv);
            break;
        }
        lines.push_back(sv.substr(0, pos + 1));
        sv.remove_prefix(pos + 1);
    }
    return lines;
}

std::string layout_str(ScreenLayout l) {
    switch (l) {
        case ScreenLayout::Vertical:   return "stacked";
        case ScreenLayout::Side:       return "side_by_side";
        case ScreenLayout::LargeSmall: return "large_top";
        case ScreenLayout::TopOnly:    return "top_only";
    }
    return "stacked";
}

std::string filter_str(Filter f) { return f == Filter::Nearest ? "nearest" : "smooth"; }

std::string volume_str(int master) {
    std::ostringstream oss;
    oss << static_cast<double>(master) / 100.0;
    return oss.str();
}

struct KeyEntry {
    std::string_view key;
    std::string value;
};

}  // namespace

std::string merge_zakuro_settings(const std::string& toml, const Config& cfg) {
    const std::vector<KeyEntry> entries = {
        {"layout", "\"" + layout_str(cfg.video.layout) + "\""},
        {"filter", "\"" + filter_str(cfg.video.filter) + "\""},
        {"volume", volume_str(cfg.audio.master)},
        {"mute", cfg.audio.master == 0 ? "true" : "false"},
    };

    const auto lines = split_lines(toml);

    // Top-level region: lines before the first [section].
    std::size_t top_end = lines.size();
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (is_section_line(lines[i])) {
            top_end = i;
            break;
        }
    }

    std::vector<bool> replaced(entries.size(), false);
    std::string result;
    result.reserve(toml.size() + 64);

    for (std::size_t i = 0; i < top_end; ++i) {
        const auto line = lines[i];
        bool handled = false;
        for (std::size_t k = 0; k < entries.size(); ++k) {
            if (!is_key_line(line, entries[k].key)) continue;
            handled = true;
            if (!replaced[k]) {  // first match replaced, later duplicates dropped
                replaced[k] = true;
                result += entries[k].key;
                result += " = ";
                result += entries[k].value;
                result += line_ending(line);
            }
            break;
        }
        if (!handled) result.append(line.data(), line.size());
    }

    bool inserting = false;
    for (bool r : replaced) inserting = inserting || !r;
    if (inserting && !result.empty() && result.back() != '\n') result += '\n';
    for (std::size_t k = 0; k < entries.size(); ++k) {
        if (replaced[k]) continue;
        result += entries[k].key;
        result += " = ";
        result += entries[k].value;
        result += '\n';
    }

    for (std::size_t i = top_end; i < lines.size(); ++i) result.append(lines[i].data(), lines[i].size());
    return result;
}

std::filesystem::path zakuro_appdata_dir(const std::filesystem::path& data_dir) {
#ifdef __APPLE__
    return data_dir / "zakuro-home" / "Library" / "Application Support";
#else
    return data_dir / "zakuro-appdata";
#endif
}

std::pair<std::string, std::string> zakuro_env(const std::filesystem::path& data_dir) {
#ifdef __APPLE__
    return {"HOME", path_to_utf8(data_dir / "zakuro-home")};
#elif defined(_WIN32)
    return {"APPDATA", path_to_utf8(data_dir / "zakuro-appdata")};
#else
    return {"XDG_CONFIG_HOME", path_to_utf8(data_dir / "zakuro-appdata")};
#endif
}

bool write_zakuro_settings(const std::filesystem::path& data_dir, const Config& cfg) {
    std::error_code ec;
    const auto dir = zakuro_appdata_dir(data_dir) / "zakuro";
    const auto settings_path = dir / "settings.toml";

    std::string toml;
    if (std::filesystem::exists(settings_path, ec) && !ec) {
        std::ifstream ifs(settings_path, std::ios::binary);
        if (!ifs) return false;
        std::ostringstream oss;
        oss << ifs.rdbuf();
        if (ifs.bad()) return false;
        toml = oss.str();
    }

    const auto merged = merge_zakuro_settings(toml, cfg);

    std::filesystem::create_directories(dir, ec);
    if (ec) return false;

    std::ofstream ofs(settings_path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(merged.data(), static_cast<std::streamsize>(merged.size()));
    return static_cast<bool>(ofs);
}

}  // namespace fab
