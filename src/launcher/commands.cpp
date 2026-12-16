#include "launcher/commands.hpp"

#include "platform/utf8path.hpp"

namespace fab {

std::vector<std::string> command_argv(const Command& c, const LauncherPaths& p) {
    switch (c.kind) {
        case CommandKind::None:
            return {};

        case CommandKind::Prepare: {
            std::vector<std::string> argv{
                path_to_utf8(p.python),
                "-I",
                "-m",
                "fabstyle_tools.build",
                "prepare",
                "--rom",  path_to_utf8(c.path),
                "--data", path_to_utf8(p.data),
            };

            if (c.variant == "en") {
                if (c.from.empty()) {
                    argv.push_back("--english");
                } else {
                    argv.push_back("--patch-from");
                    argv.push_back(path_to_utf8(c.from));
                }
            }

            argv.push_back("--cancel-on-stdin-eof");
            return argv;
        }

        case CommandKind::Recompile:
            return {path_to_utf8(p.recomp), "build", path_to_utf8(c.path), path_to_utf8(c.from)};

        case CommandKind::Launch: {
            std::vector<std::string> argv{
                path_to_utf8(p.zakuro),
                path_to_utf8(c.path),
                "--data",
                path_to_utf8(p.data),
            };

            for (const auto& arg : c.extra) {
                argv.push_back(arg);
            }

            return argv;
        }
    }

    return {};
}

}  // namespace fab
