// Maps wizard Commands to child process argv (UTF-8 strings, see platform/utf8path.hpp).
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "launcher/wizard.hpp"

namespace fab {

struct LauncherPaths {
    std::filesystem::path python;
    std::filesystem::path toolchain;
    std::filesystem::path sdk;
    std::filesystem::path data;
};

// argv for a command; empty for CommandKind::None.
std::vector<std::string> command_argv(const Command& c, const LauncherPaths& p);

}  // namespace fab
