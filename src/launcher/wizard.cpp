#include "launcher/wizard.hpp"

#include "platform/utf8path.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>

namespace fab {
namespace fs = std::filesystem;
namespace {

const char* const kPrepared = "prepared-0.3.0";  // written by fabstyle_tools.build prepare

std::string variant_name(GameVariant v) { return v == GameVariant::Jp ? "jp" : "en"; }

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

int hexv(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool peek_low_surrogate(const std::string& s, std::size_t i, std::uint32_t& lo) {
    if (i + 6 > s.size()) return false;
    if (s[i] != '\\' || s[i + 1] != 'u') return false;
    std::uint32_t v = 0;
    for (std::size_t k = i + 2; k < i + 6; ++k) {
        int d = hexv(s[k]);
        if (d < 0) return false;
        v = (v << 4) | static_cast<std::uint32_t>(d);
    }
    if (v < 0xDC00u || v > 0xDFFFu) return false;
    lo = v;
    return true;
}

bool read_json_string(const std::string& s, std::size_t& i, std::string& out) {
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    out.clear();
    while (i < s.size()) {
        char c = s[i];
        if (c == '"') { ++i; return true; }
        if (c != '\\') { out.push_back(c); ++i; continue; }
        if (i + 1 >= s.size()) return false;
        char e = s[++i]; ++i;
        switch (e) {
            case '"':  out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/':  out.push_back('/'); break;
            case 'b':  out.push_back('\b'); break;
            case 'f':  out.push_back('\f'); break;
            case 'n':  out.push_back('\n'); break;
            case 'r':  out.push_back('\r'); break;
            case 't':  out.push_back('\t'); break;
            case 'u': {
                if (i + 4 > s.size()) return false;
                std::uint32_t cp = 0;
                for (int k = 0; k < 4; ++k) {
                    int v = hexv(s[i + static_cast<std::size_t>(k)]);
                    if (v < 0) return false;
                    cp = (cp << 4) | static_cast<std::uint32_t>(v);
                }
                i += 4;
                if (cp >= 0xD800u && cp <= 0xDBFFu) {
                    std::uint32_t lo = 0;
                    if (peek_low_surrogate(s, i, lo)) {
                        cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                        i += 6;
                    }
                }
                append_utf8(out, cp);
                break;
            }
            default: return false;
        }
    }
    return false;
}

bool json_field_pos(const std::string& s, const std::string& key, std::size_t& value_pos) {
    const std::string needle = "\"" + key + "\"";
    if (needle.empty()) return false;
    std::size_t pos = 0;
    while ((pos = s.find(needle, pos)) != std::string::npos) {
        std::size_t i = pos + needle.size();
        const std::size_t n = s.size();
        while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
        if (i >= n || s[i] != ':') { pos += needle.size(); continue; }
        ++i;
        while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
        if (i >= n) return false;
        value_pos = i;
        return true;
    }
    return false;
}

bool json_int_field(const std::string& line, const std::string& key, long long& out) {
    std::size_t pos = 0;
    if (!json_field_pos(line, key, pos)) return false;
    const char c = line[pos];
    if (!(c == '-' || (c >= '0' && c <= '9'))) return false;
    char* end = nullptr;
    const long long v = std::strtoll(line.c_str() + pos, &end, 10);
    if (end != line.c_str() + pos) { out = v; return true; }
    return false;
}

void apply_progress_counts(const std::string& line, Progress& out) {
    long long v = 0;
    if (json_int_field(line, "bytes", v)) out.bytes = v;
    if (json_int_field(line, "total", v)) out.total = v;
}

}  // namespace

bool parse_progress_line(const std::string& line, Progress& out) {
    out = Progress{};
    std::size_t i = 0;
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\n' || line[i] == '\r')) ++i;
    if (i >= line.size() || line[i] != '{') return false;

    std::size_t pos = 0;
    if (!json_field_pos(line, "phase", pos) || !read_json_string(line, pos, out.phase)) return false;
    if (json_field_pos(line, "message", pos)) read_json_string(line, pos, out.message);
    if (json_field_pos(line, "log", pos)) read_json_string(line, pos, out.log);
    if (json_field_pos(line, "failed_phase", pos)) read_json_string(line, pos, out.failed_phase);
    apply_progress_counts(line, out);

    if (json_field_pos(line, "progress", pos)) {
        const char c = line[pos];
        if ((c >= '0' && c <= '9') || c == '-') {
            char* end = nullptr;
            const double v = std::strtod(line.c_str() + pos, &end);
            if (end != line.c_str() + pos) out.progress = v;
        }
    }
    return true;
}

std::string progress_title(CommandKind k) {
    return k == CommandKind::Prepare ? "Setting up the game" : "Working...";
}

Wizard::Wizard(Config cfg, DataDirs dirs)
    : cfg_(std::move(cfg)), dirs_(std::move(dirs)) {}

fs::path Wizard::rom() const {
    if (cfg_.game.rom.empty()) return {};
    return path_from_utf8(cfg_.game.rom);
}

bool Wizard::rom_present() const {
    if (cfg_.game.rom.empty()) return false;
    std::error_code ec;
    return fs::is_regular_file(rom(), ec);
}

bool Wizard::prepared() const {
    std::ifstream in(dirs_.root / kPrepared);
    if (!in) return false;
    std::string word;
    if (!(in >> word)) return false;
    return word == variant_name(cfg_.game.variant);
}

bool Wizard::save() {
    return save_config(dirs_.config_file, cfg_);
}

Command Wizard::start() {
    return advance();
}

Command Wizard::advance() {
    active_ = CommandKind::None;
    error_.clear();

    if (!rom_present()) {
        state_ = LauncherState::NeedDump;
        return {};
    }
    if (!prepared()) {
        state_ = LauncherState::ChoosePatch;
        return {};
    }
    state_ = LauncherState::Ready;
    return {};
}

Command Wizard::on_dump_chosen(const fs::path& r) {
    if (state_ != LauncherState::NeedDump || busy()) return {};

    cfg_.game.rom = path_to_utf8(r);
    save();
    // A new dump is unchecked until prepare runs again: drop the old done marker.
    std::error_code ec;
    fs::remove(dirs_.root / kPrepared, ec);
    error_.clear();
    state_ = LauncherState::ChoosePatch;
    return {};
}

Command Wizard::on_patch_choice(const PatchChoice& c) {
    if (state_ != LauncherState::ChoosePatch || busy()) return {};

    cfg_.game.variant = (c.kind == PatchKind::Japanese) ? GameVariant::Jp : GameVariant::En;
    save();
    error_.clear();
    pending_error_.clear();

    state_ = LauncherState::Preparing;
    active_ = CommandKind::Prepare;

    return Command{CommandKind::Prepare,
                   rom(),
                   variant_name(cfg_.game.variant),
                   c.kind == PatchKind::From ? c.from : fs::path{},
                   {}};
}

void Wizard::on_progress(const Progress& p) {
    progress_ = p;
    if (!p.log.empty()) log_ = path_from_utf8(p.log);
    if (p.phase == "error") pending_error_ = p.message;
}

Command Wizard::on_process_exited(int code) {
    if (!busy()) return {};

    active_ = CommandKind::None;

    std::string msg = pending_error_.empty()
                          ? "process exited with code " + std::to_string(code)
                          : pending_error_;
    pending_error_.clear();

    if (code == 0) return advance();

    if (code == 2) {
        cfg_.game.rom.clear();
        save();
        state_ = LauncherState::NeedDump;
        error_ = msg;
        return {};
    }

    state_ = LauncherState::ChoosePatch;
    error_ = msg;
    return {};
}

Command Wizard::launch_command() const {
    std::vector<std::string> extra;
    if (cfg_.video.window_mode != WindowMode::Windowed) extra.push_back("--fullscreen");
    extra.push_back("--scale");
    extra.push_back(std::to_string(cfg_.video.scale));
    return Command{CommandKind::Launch, rom(), {}, {}, std::move(extra)};
}

Command Wizard::on_play() {
    if (state_ != LauncherState::Ready) return {};

    if (!rom_present()) {
        state_ = LauncherState::NeedDump;
        error_ = "Your game dump was moved or deleted. Choose it again.";
        return {};
    }

    state_ = LauncherState::Running;
    return launch_command();
}

Command Wizard::on_game_exited(int code) {
    if (state_ != LauncherState::Running) return {};

    if (code == 0) {
        state_ = LauncherState::Ready;
        return {};
    }

    state_ = LauncherState::Error;
    error_ = "Zakuro exited with code " + std::to_string(code);
    log_ = dirs_.root / "zakuro.log";
    return {};
}

void Wizard::on_cancel() {
    if (!busy()) return;
    active_ = CommandKind::None;
    error_.clear();
    pending_error_.clear();
    state_ = LauncherState::ChoosePatch;
}

}  // namespace fab
