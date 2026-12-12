// First-run wizard for the launcher: a pure state machine. Inputs are events from the UI and the
// child processes; outputs are Commands the caller runs (ProcessRunner) and reports back.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "platform/config.hpp"
#include "platform/paths.hpp"

namespace fab {

enum class LauncherState { NeedDump, ChoosePatch, Preparing, Ready, Running, Error };

enum class PatchKind { Download, From, Japanese };
struct PatchChoice {
    PatchKind kind = PatchKind::Download;
    std::filesystem::path from;  // PatchKind::From only
};

enum class CommandKind { None, Prepare, Launch };
struct Command {
    CommandKind kind = CommandKind::None;
    std::filesystem::path path;      // the ROM (Prepare and Launch)
    std::string variant;             // Prepare: "jp" or "en"
    std::filesystem::path from;      // Prepare: local patch zip or folder, empty to download
    std::vector<std::string> extra;  // Launch: extra Zakuro flags
};

// One stdout line of fabstyle_tools.build, already decoded from JSON to UTF-8 strings.
struct Progress {
    std::string phase;
    double progress = 0.0;
    std::string message;
    std::string log;           // empty when the line has no "log" key
    std::string failed_phase;  // phase == "error" only
    long long bytes = -1;      // download progress, -1 when absent
    long long total = -1;
};

// Progress screen title for the command that is running.
std::string progress_title(CommandKind kind);

// Parses one JSON object line. Returns false when the line is not an object with a "phase" string.
bool parse_progress_line(const std::string& line, Progress& out);

class Wizard {
public:
    Wizard(Config cfg, DataDirs dirs);

    // Computes the first state from the config and disk (dump present, prepared marker).
    // Also used by the Error screen's Back button.
    Command start();

    LauncherState state() const { return state_; }
    const std::string& error() const { return error_; }
    const std::filesystem::path& log_path() const { return log_; }
    const Progress& progress() const { return progress_; }
    // The one Config instance: Settings edits it in place and Wizard saves it.
    Config& config() { return cfg_; }
    // Forget the previous step's progress (called when a new child starts).
    void reset_progress() { progress_ = Progress{}; }
    // Replaces the config after the Settings overlay changed it; call start() to re-evaluate.
    void set_config(const Config& c) { cfg_ = c; }
    // True while a child process started by a command is still expected to exit.
    bool busy() const { return active_ != CommandKind::None; }
    // The command whose exit is awaited (None when idle).
    CommandKind active_command() const { return active_; }

    Command on_dump_chosen(const std::filesystem::path& rom);
    Command on_patch_choice(const PatchChoice& choice);
    void on_progress(const Progress& p);
    // Exit code of the child started by the last command. Null-safe when nothing is active.
    Command on_process_exited(int code);
    Command on_play();
    // Exit code of Zakuro. 0 -> Ready, other -> Error (log: <data>/zakuro.log).
    Command on_game_exited(int code);
    // Prepare cancelled by the user: back to the language choice.
    void on_cancel();

    // The dump chosen by the player (empty when none).
    std::filesystem::path rom() const;

private:
    bool rom_present() const;
    bool prepared() const;  // <data>/prepared-0.3.0 names the configured variant
    bool save();
    Command advance();
    Command launch_command() const;

    Config cfg_;
    DataDirs dirs_;
    LauncherState state_ = LauncherState::NeedDump;
    CommandKind active_ = CommandKind::None;  // child whose exit is awaited
    std::string error_;
    std::filesystem::path log_;
    Progress progress_;
    std::string pending_error_;               // message from an "error" progress line
};

}  // namespace fab
