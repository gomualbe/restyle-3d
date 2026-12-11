// FabStyleGame entry. Usage:
//   FabStyleGame_<v> [--data <dir>] [--assets <dir>] [--code <code.bin>] [--headless] [--trace-calls]
// --headless runs only the guest, prints the halt message on stdout and exits 0 (exit 5 on a fault,
// 4 for an unimplemented instruction). Otherwise a window is opened; the guest keeps its status.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>  // GUI subsystem: SDL supplies WinMain and passes UTF-8 argv
#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"

#include "fabstyle/arm_exec_vfp.h"
#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"
#include "game/guest.hpp"
#include "game/screens.hpp"
#include "game/window.hpp"
#include "platform/config.hpp"
#include "platform/paths.hpp"
#include "platform/utf8path.hpp"
#include "runtime/loader.hpp"
#include "runtime/memory.hpp"

extern "C" int fab_trace_calls;  // set by dispatch.cpp when --trace-calls is given

namespace fs = std::filesystem;

namespace {

CPUContext g_ctx;
CPUContext* current_ctx() { return &g_ctx; }

struct Options {
    std::optional<fs::path> data;
    std::optional<fs::path> assets;
    std::optional<fs::path> code;
    bool headless = false;
    bool trace = false;
};

// argv is UTF-8: SDL_main.h's WinMain wrapper converts the wide command line (see SDL_RunApp).
bool parse_args(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--data" && i + 1 < argc) o.data = fab::path_from_utf8(argv[++i]);
        else if (a == "--assets" && i + 1 < argc) o.assets = fab::path_from_utf8(argv[++i]);
        else if (a == "--code" && i + 1 < argc) o.code = fab::path_from_utf8(argv[++i]);
        else if (a == "--headless") o.headless = true;
        else if (a == "--trace-calls") o.trace = true;
        else return false;
    }
    return true;
}

// SDL returns UTF-8 and owns the string; u8path keeps non-ASCII profile paths intact.
fs::path exe_dir() {
    const char* base = SDL_GetBasePath();
    return base ? fs::u8path(base) : fs::current_path();
}

bool read_file(const fs::path& path, std::vector<uint8_t>& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

// Loads the guest image into g_ctx and returns the entry function, or nullptr after printing why.
GuestFunc boot_guest(const fs::path& assets, const std::optional<fs::path>& code_override) {
    fab::ExHeaderInfo eh{};
    if (!fab::load_exheader(assets / "exheader.json", eh)) {
        std::fprintf(stderr, "error: cannot read %s\n", fab::path_to_utf8(assets / "exheader.json").c_str());
        return nullptr;
    }
#ifdef FAB_CODE_FILE
    const fs::path fallback = FAB_CODE_FILE;
#else
    const fs::path fallback = assets / "exefs" / "code.bin";
#endif
    const fs::path code_path = fab::resolve_code_path(exe_dir(), code_override, fallback);
    std::vector<uint8_t> code;
    if (!read_file(code_path, code)) {
        std::fprintf(stderr, "error: cannot read %s\n", fab::path_to_utf8(code_path).c_str());
        return nullptr;
    }
    if (!fab::mem_init()) return nullptr;
    fab::fault_install(current_ctx);
    fab::fault_set_func_table(g_func_table, g_func_count);
    if (!fab::load_code(code, eh, g_ctx)) {
        std::fprintf(stderr, "error: load_code failed\n");
        return nullptr;
    }
    g_ctx.fpscr = 0x03C00000u;               // 3DS default FPSCR
    arm_fpenv_sync(&g_ctx);
    GuestFunc entry = lookup_func(0x00100000u);
    if (!entry) std::fprintf(stderr, "error: no function at the entry point 0x00100000\n");
    return entry;
}

int run_headless(fab::GuestRunner& runner) {
    runner.join();
    const fab::GuestStatus st = runner.status();
    if (st.state == fab::GuestState::Faulted) return st.exit_code;  // line already on stderr
    std::printf("%s\n", st.message.c_str());
    std::fflush(stdout);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!parse_args(argc, argv, opt)) {
        std::fprintf(stderr, "usage: FabStyleGame [--data <dir>] [--assets <dir>] [--code <file>] [--headless] [--trace-calls]\n");
        return 2;
    }
    const fab::DataDirs dirs = opt.data ? fab::data_dirs_for_root(*opt.data)
                                        : fab::resolve_data_dirs(exe_dir());
    const fs::path assets = opt.assets ? *opt.assets : dirs.assets;

    fab::Config cfg;
    if (!fab::load_config(dirs.config_file, cfg))
        std::fprintf(stderr, "warning: cannot read %s, using defaults\n", fab::path_to_utf8(dirs.config_file).c_str());

    fab_trace_calls = opt.trace ? 1 : 0;
    GuestFunc entry = boot_guest(assets, opt.code);
    if (!entry) return 1;

    fab::GuestRunner runner;
    runner.start(g_ctx, entry);
    if (opt.headless) return run_headless(runner);
    return run_window(cfg, runner, dirs.config_file, exe_dir());
}
