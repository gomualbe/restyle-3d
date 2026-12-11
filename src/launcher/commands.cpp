#include "launcher/commands.hpp"

#include "launcher/utf8path.hpp"

namespace fab {

std::vector<std::string> command_argv(const Command& c, const LauncherPaths& p) {
    std::vector<std::string> argv;
    const std::string python = path_to_utf8(p.python);
    const std::string data = path_to_utf8(p.data);
    switch (c.kind) {
        case CommandKind::None:
            return argv;
        case CommandKind::Import:
            argv = {python, "-I", "-m", "fabstyle_tools.build", "import",
                    "--rom", path_to_utf8(c.path), "--data", data, "--cancel-on-stdin-eof"};
            break;
        case CommandKind::PatchDownload:
            argv = {python, "-I", "-m", "fabstyle_tools.build", "patch",
                    "--data", data, "--download", "--cancel-on-stdin-eof"};
            break;
        case CommandKind::PatchFrom:
            argv = {python, "-I", "-m", "fabstyle_tools.build", "patch",
                    "--data", data, "--from", path_to_utf8(c.path), "--cancel-on-stdin-eof"};
            break;
        case CommandKind::Build:
            argv = {python, "-I", "-m", "fabstyle_tools.build", "game",
                    "--variant", c.variant, "--data", data,
                    "--sdk", path_to_utf8(p.sdk), "--toolchain", path_to_utf8(p.toolchain),
                    "--cancel-on-stdin-eof"};
            break;
        case CommandKind::Launch:
            argv = {path_to_utf8(c.path), "--data", data};
            break;
    }
    return argv;
}

}  // namespace fab
