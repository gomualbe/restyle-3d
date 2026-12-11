#pragma once

#include <filesystem>
#include <optional>

namespace fab {

struct DataDirs {
    std::filesystem::path root;
    std::filesystem::path assets;
    std::filesystem::path mods;    // mods/ root; title subfolders are created by later tasks
    std::filesystem::path cache;
    std::filesystem::path logs;
    std::filesystem::path saves;
    std::filesystem::path config_file;
};

// Every field derived from `root` (assets, mods, cache, logs, saves, config.ini); creates the
// directories. Used by resolve_data_dirs and by the --data override.
DataDirs data_dirs_for_root(const std::filesystem::path& root);

// Portable mode: <exe_dir>/portable.txt exists -> root is <exe_dir>/data.
// Otherwise root is <user data base>/FabStyle (Linux: fabstyle), where the base is
// %APPDATA% (Windows), ~/Library/Application Support (macOS) or $XDG_DATA_HOME
// falling back to ~/.local/share (Linux). Missing directories are created.
// `user_data_base` replaces the platform base; it exists so tests never touch the real profile.
DataDirs resolve_data_dirs(const std::filesystem::path& exe_dir,
                           const std::optional<std::filesystem::path>& user_data_base);

inline DataDirs resolve_data_dirs(const std::filesystem::path& exe_dir) {
    return resolve_data_dirs(exe_dir, std::nullopt);
}

// Code image the executable runs: an explicit path wins; else <exe_dir>/code.bin when that file
// exists (variant builds copy it there, see fabstyle_tools.build); else `fallback`.
std::filesystem::path resolve_code_path(const std::filesystem::path& exe_dir,
                                        const std::optional<std::filesystem::path>& explicit_code,
                                        const std::filesystem::path& fallback);

}  // namespace fab
