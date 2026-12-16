// Maps wizard Commands to child process argv (UTF-8 strings, see platform/utf8path.hpp).
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "launcher/wizard.hpp"

namespace fab {

struct LauncherPaths {
    std::filesystem::path python;
    std::filesystem::path zakuro;  // zakuro/zakuro.exe
    std::filesystem::path data;    // the Zakuro data folder (mods/, user/, prepared-0.3.0)
    std::filesystem::path recomp;  // recomp/3dsrecomp.exe (smooth movies); missing file = step off
    std::filesystem::path cc_bin;  // recomp/llvm-mingw/bin, put first in PATH for 3dsrecomp
};

// argv for a command; empty for CommandKind::None.
std::vector<std::string> command_argv(const Command& c, const LauncherPaths& p);

}  // namespace fab
