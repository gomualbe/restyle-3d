// First-run wizard for the launcher: a pure state machine. Inputs are events from the UI and the
// child processes; outputs are Commands the caller runs (ProcessRunner) and reports back.
#pragma once

#include <filesystem>
#include <string>

#include "platform/config.hpp"
#include "platform/paths.hpp"

namespace fab {

enum class LauncherState { NeedDump, ChoosePatch, Building, Ready, Running, Error };

enum class PatchKind { Download, From, Japanese };
struct PatchChoice {
    PatchKind kind = PatchKind::Download;
    std::filesystem::path from;  // PatchKind::From only
};

enum class CommandKind { None, Import, PatchDownload, PatchFrom, Build, Launch };
struct Command {
    CommandKind kind = CommandKind::None;
    std::filesystem::path path;  // ROM, patch zip/folder, or game exe (Launch)
    std::string variant;         // Build: "jp" or "en"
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

    // Computes the first state from disk and returns the command to run (None or Build).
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
    // Exit code of the game. 0 -> Ready, 3 -> reload config and rebuild/relaunch, other -> Error.
    Command on_game_exited(int code, const Config& reloaded);
    // Build cancelled by the user: goes to Error with "Build cancelled".
    void on_cancel();

    // Path of cache/<variant>/FabStyleGame.exe.
    std::filesystem::path game_exe() const;

private:
    bool assets_valid() const;
    bool patch_installed() const;
    bool cache_valid() const;
    bool save();
    Command advance();
    Command fail_to_error(const std::string& message,
                          const std::filesystem::path& log = {});

    Config cfg_;
    DataDirs dirs_;
    LauncherState state_ = LauncherState::NeedDump;
    CommandKind active_ = CommandKind::None;  // child whose exit is awaited
    bool relaunch_ = false;                   // relaunch once the rebuild finishes
    std::string verified_variant_;            // variant whose cache build.py checked this session
    std::string error_;
    std::filesystem::path log_;
    Progress progress_;
    std::string pending_error_;               // message from an "error" progress line
    std::string pending_failed_phase_;
};

}  // namespace fab
