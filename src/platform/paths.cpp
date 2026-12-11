#include "platform/paths.hpp"

#include <cstdlib>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fab {

namespace {

#ifndef _WIN32
std::filesystem::path env_path(const char* name) {
    const char* v = std::getenv(name);
    return v ? std::filesystem::path(v) : std::filesystem::path();
}
#endif

std::filesystem::path user_data_folder_name() {
#if defined(_WIN32) || defined(__APPLE__)
    return "FabStyle";
#else
    return "fabstyle";
#endif
}

std::filesystem::path default_user_data_base() {
#ifdef _WIN32
    // Wide API so non-ASCII profile names survive.
    std::wstring buf(MAX_PATH, L'\0');
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf.data(), static_cast<DWORD>(buf.size()));
    if (n == 0 || n >= buf.size()) return {};  // unset, or longer than MAX_PATH: treat as unknown
    buf.resize(n);
    return std::filesystem::path(buf);
#elif defined(__APPLE__)
    auto home = env_path("HOME");
    return home.empty() ? home : home / "Library" / "Application Support";
#else
    auto xdg = env_path("XDG_DATA_HOME");
    if (!xdg.empty()) return xdg;
    auto home = env_path("HOME");
    return home.empty() ? home : home / ".local" / "share";
#endif
}

}  // namespace

DataDirs data_dirs_for_root(const std::filesystem::path& root) {
    DataDirs d;
    d.root = root;
    d.assets = root / "assets";
    d.mods = root / "mods";
    d.cache = root / "cache";
    d.logs = root / "logs";
    d.saves = root / "saves";
    d.config_file = root / "config.ini";

    std::error_code ec;
    for (const auto& dir : {d.assets, d.mods, d.cache, d.logs, d.saves})
        std::filesystem::create_directories(dir, ec);  // errors ignored
    return d;
}

DataDirs resolve_data_dirs(const std::filesystem::path& exe_dir,
                           const std::optional<std::filesystem::path>& user_data_base) {
    DataDirs dirs;

    std::error_code ec;
    if (std::filesystem::exists(exe_dir / "portable.txt", ec)) {
        dirs.root = exe_dir / "data";
    } else {
        auto base = user_data_base.value_or(default_user_data_base());
        if (base.empty()) {
            dirs.root = exe_dir / "data";
        } else {
            dirs.root = base / user_data_folder_name();
        }
    }

    return data_dirs_for_root(dirs.root);
}

}  // namespace fab

namespace fab {

std::filesystem::path resolve_code_path(const std::filesystem::path& exe_dir,
                                        const std::optional<std::filesystem::path>& explicit_code,
                                        const std::filesystem::path& fallback) {
    if (explicit_code.has_value()) return *explicit_code;
    const auto candidate = exe_dir / "code.bin";
    std::error_code ec;
    if (std::filesystem::is_regular_file(candidate, ec)) return candidate;
    return fallback;
}

}  // namespace fab
