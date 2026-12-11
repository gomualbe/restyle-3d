#include "launcher/wizard.hpp"

#include "platform/utf8path.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

namespace fab {
namespace {

const char* const kPatchRel = "0004000000071D00/exefs/code.ips";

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

std::string progress_title(CommandKind kind) {
    switch (kind) {
        case CommandKind::Import:
            return "Importing game files";
        case CommandKind::PatchDownload:
        case CommandKind::PatchFrom:
            return "Installing English patch";
        case CommandKind::Build:
            return "Building game";
        default:
            return "Working...";
    }
}

Wizard::Wizard(Config cfg, DataDirs dirs)
    : cfg_(std::move(cfg)), dirs_(std::move(dirs)) {}

bool Wizard::assets_valid() const {
    std::error_code ec;
    return std::filesystem::is_regular_file(dirs_.assets / "exefs" / "code.bin", ec);
}

bool Wizard::patch_installed() const {
    std::error_code ec;
    return std::filesystem::is_regular_file(dirs_.mods / kPatchRel, ec);
}

bool Wizard::cache_valid() const {
    std::error_code ec;
    return std::filesystem::is_regular_file(
        dirs_.cache / variant_name(cfg_.game.variant) / "manifest.json", ec);
}

std::filesystem::path Wizard::game_exe() const {
    return dirs_.cache / variant_name(cfg_.game.variant) / "FabStyleGame.exe";
}

bool Wizard::save() { return save_config(dirs_.config_file, cfg_); }

Command Wizard::start() { return advance(); }

Command Wizard::advance() {
    active_ = CommandKind::None;
    error_.clear();

    if (!assets_valid()) {
        state_ = LauncherState::NeedDump;
        return Command{};
    }

    if (cfg_.game.variant == GameVariant::En && !patch_installed()) {
        state_ = LauncherState::ChoosePatch;
        return Command{};
    }

    // A cache from an earlier release may hold a stale exe: trust it only after build.py has
    // checked its key once in this session (a Build exit 0 sets verified_variant_).
    if (cache_valid() && verified_variant_ == variant_name(cfg_.game.variant)) {
        if (relaunch_) {
            relaunch_ = false;
            state_ = LauncherState::Running;
            return Command{CommandKind::Launch, game_exe(), std::string{}};
        }
        state_ = LauncherState::Ready;
        return Command{};
    }

    state_ = LauncherState::Building;
    active_ = CommandKind::Build;
    return Command{CommandKind::Build, std::filesystem::path{}, variant_name(cfg_.game.variant)};
}

Command Wizard::on_dump_chosen(const std::filesystem::path& rom) {
    if (state_ != LauncherState::NeedDump || busy()) return Command{};
    active_ = CommandKind::Import;
    return Command{CommandKind::Import, rom, std::string{}};
}

Command Wizard::on_patch_choice(const PatchChoice& choice) {
    if (state_ != LauncherState::ChoosePatch || busy()) return Command{};
    switch (choice.kind) {
        case PatchKind::Japanese:
            cfg_.game.variant = GameVariant::Jp;
            save();
            return advance();
        case PatchKind::Download:
            cfg_.game.variant = GameVariant::En;
            save();
            error_.clear();
            active_ = CommandKind::PatchDownload;
            return Command{CommandKind::PatchDownload, std::filesystem::path{}, std::string{}};
        case PatchKind::From:
            cfg_.game.variant = GameVariant::En;
            save();
            error_.clear();
            active_ = CommandKind::PatchFrom;
            return Command{CommandKind::PatchFrom, choice.from, std::string{}};
    }
    return Command{};
}

void Wizard::on_progress(const Progress& p) {
    progress_ = p;
    if (!p.log.empty()) log_ = path_from_utf8(p.log);
    if (p.phase == "error") {
        pending_error_ = p.message;
        pending_failed_phase_ = p.failed_phase;
    }
}

Command Wizard::fail_to_error(const std::string& message, const std::filesystem::path& log) {
    state_ = LauncherState::Error;
    error_ = message;
    relaunch_ = false;
    if (!log.empty()) log_ = log;
    else if (log_.empty()) log_ = dirs_.logs / "build.log";
    active_ = CommandKind::None;
    return Command{};
}

Command Wizard::on_process_exited(int code) {
    if (!busy()) return Command{};

    const CommandKind kind = active_;
    active_ = CommandKind::None;

    if (code == 0) {
        switch (kind) {
            case CommandKind::Import:
            case CommandKind::PatchDownload:
            case CommandKind::PatchFrom:
                pending_error_.clear();
                pending_failed_phase_.clear();
                return advance();
            case CommandKind::Build:
                pending_error_.clear();
                verified_variant_ = variant_name(cfg_.game.variant);
                if (relaunch_) {
                    relaunch_ = false;
                    state_ = LauncherState::Running;
                    return Command{CommandKind::Launch, game_exe(), std::string{}};
                }
                state_ = LauncherState::Ready;
                return Command{};
            default:
                break;
        }
    }

    std::string message = pending_error_.empty()
                              ? "process exited with code " + std::to_string(code)
                              : pending_error_;
    pending_error_.clear();
    pending_failed_phase_.clear();

    switch (kind) {
        case CommandKind::Import:
            state_ = LauncherState::NeedDump;
            error_ = message;
            return Command{};
        case CommandKind::PatchDownload:
        case CommandKind::PatchFrom:
            state_ = LauncherState::ChoosePatch;
            error_ = message;
            return Command{};
        default:
            return fail_to_error(message);
    }
}

Command Wizard::on_play() {
    if (state_ != LauncherState::Ready) return Command{};
    state_ = LauncherState::Running;
    return Command{CommandKind::Launch, game_exe(), std::string{}};
}

Command Wizard::on_game_exited(int code, const Config& reloaded) {
    if (state_ != LauncherState::Running) return Command{};
    if (code == 0) { state_ = LauncherState::Ready; return Command{}; }
    if (code == 3) { cfg_ = reloaded; relaunch_ = true; return advance(); }
    relaunch_ = false;
    return fail_to_error("game exited with code " + std::to_string(code),
                         dirs_.logs / "game.log");
}

void Wizard::on_cancel() {
    if (!busy()) return;
    const CommandKind kind = active_;
    active_ = CommandKind::None;
    relaunch_ = false;
    error_.clear();
    switch (kind) {
        case CommandKind::Import:
            state_ = LauncherState::NeedDump;
            return;
        case CommandKind::PatchDownload:
        case CommandKind::PatchFrom:
            state_ = LauncherState::ChoosePatch;
            return;
        default:
            fail_to_error("Build cancelled");
            return;
    }
}

}  // namespace fab
