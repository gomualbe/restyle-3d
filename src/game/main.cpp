// FabStyleGame entry. Usage:
//   FabStyleGame_<v> [--data <dir>] [--assets <dir>] [--code <code.bin>] [--cache <dir>] [--headless] [--trace-calls]
//                    [--trace-svc] [--frames N] [--strict | --tolerant]
// --headless runs only the guest, prints the halt message on stdout and exits 0 (exit 5 on a fault,
// 4 for an unimplemented instruction). Exit 6: the code image does not match the recompiled code
// (SHA-256 check at boot). Otherwise a window is opened; the guest keeps its status.
// --frames N (headless) stops with exit 0 after N consecutive GSP vblank waits by one thread.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>  // GUI subsystem: SDL supplies WinMain and passes UTF-8 argv
#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"

#include "fabstyle/arm_exec_vfp.h"
#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"
#include "fabstyle/guest_control.h"
#include "game/frame_loop.hpp"
#include "game/guest.hpp"
#include "game/input.hpp"
#include "game/screens.hpp"
#include "game/window.hpp"
#include "hle/fs_archive.hpp"
#include "hle/dsp.hpp"
#include "hle/gsp.hpp"
#include "hle/hid.hpp"
#include "hle/misc_services.hpp"
#include "hle/service.hpp"
#include "platform/config.hpp"
#include "platform/paths.hpp"
#include "platform/utf8path.hpp"
#include "runtime/kernel/kthread.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/svc.hpp"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/loader.hpp"
#include "runtime/memory.hpp"

extern "C" int fab_trace_calls;  // set by dispatch.cpp when --trace-calls is given

namespace fs = std::filesystem;

extern "C" const int fab_game_variant_en;

namespace {

CPUContext g_ctx;

struct Options {
    std::optional<fs::path> data;
    std::optional<fs::path> assets;
    std::optional<fs::path> code;
    std::optional<fs::path> cache;    // --cache DIR: overrides the cache directory (RomFS images)
    bool headless = false;
    bool trace = false;               // --trace-calls
    bool trace_svc = false;           // --trace-svc
    std::optional<uint32_t> frames;   // --frames N
    std::optional<bool> strict;       // --strict (true) / --tolerant (false); unset = mode default
};

// argv is UTF-8: SDL_main.h's WinMain wrapper converts the wide command line (see SDL_RunApp).
bool parse_args(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--data" || a == "--assets" || a == "--code" || a == "--cache") {
            if (i + 1 >= argc) return false;
            const fs::path p = fab::path_from_utf8(std::string(argv[++i]));
            if (a == "--data") o.data = p;
            else if (a == "--assets") o.assets = p;
            else if (a == "--code") o.code = p;
            else o.cache = p;
        } else if (a == "--headless") { o.headless = true; }
        else if (a == "--trace-calls") { o.trace = true; }
        else if (a == "--trace-svc") { o.trace_svc = true; }
        else if (a == "--frames") {
            if (i + 1 >= argc) return false;
            const std::string v(argv[++i]);
            if (v.empty()) return false;
            char* end = nullptr;
            const unsigned long n = std::strtoul(v.c_str(), &end, 10);
            if (end == nullptr || *end != '\0') return false;
            o.frames = static_cast<uint32_t>(n);
        } else if (a == "--strict") { o.strict = true; }
        else if (a == "--tolerant") { o.strict = false; }
        else { return false; }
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

// exit code main() returns when boot_guest() fails: 1 generic, 6 code image mismatch
int g_boot_exit = 1;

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
    std::string actual_sha;
    if (!fab::code_matches_sha256(code, g_code_sha256, &actual_sha)) {
        std::fprintf(stderr,
                     "error: the code image %s does not match the recompiled code: sha256 is %s, the generated tables expect %s\n",
                     fab::path_to_utf8(code_path).c_str(), actual_sha.c_str(), g_code_sha256);
        g_boot_exit = 6;
        return nullptr;
    }
    if (!fab::mem_init()) return nullptr;
    fab::kern::init_system_memory(fab::kern::SysConfig{});
    fab::fault_install([]() -> CPUContext* { return fab::current_guest_ctx(&g_ctx); });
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
    return st.exit_code;
}

const fab::GameVariant kBuildVariant =
    fab_game_variant_en ? fab::GameVariant::En : fab::GameVariant::Jp;

constexpr const char* variant_name(fab::GameVariant v) {
    return v == fab::GameVariant::En ? "en" : "jp";
}

void warn_if_variant_mismatch(fab::GameVariant configured) {
    if (configured != kBuildVariant) {
        std::fprintf(stderr,
                     "warning: config.ini variant is %s, this executable is %s; using %s\n",
                     variant_name(configured),
                     variant_name(kBuildVariant),
                     variant_name(kBuildVariant));
    }
}

fab::hle::FsRoots make_fs_roots(const fab::DataDirs& dirs, const fs::path& assets, fab::GameVariant variant) {
    fab::hle::FsRoots roots{};

    roots.romfs = assets / "romfs";
    roots.romfs_overlay = (variant == fab::GameVariant::En)
                              ? dirs.mods / "0004000000071D00" / "romfs"
                              : fs::path{};
    roots.savedata = dirs.saves / "savedata";
    roots.extdata = dirs.saves / "extdata";
    roots.romfs_image = dirs.cache / (variant == fab::GameVariant::En ? "romfs_en.bin" : "romfs_jp.bin");

    return roots;
}

void configure_runtime(const fab::DataDirs& dirs, const fs::path& assets, fab::GameVariant variant, bool strict) {
    fab::hle::set_strict(strict);

    fab::kern::set_entry_resolver(&lookup_func);

    fab::hle::install();
    fab::hle::install_misc_services();
    fab::hle::install_hid_service();
    fab::hle::install_gsp_gpu();

    fab::hle::install_fs(make_fs_roots(dirs, assets, variant));

    fab::hle::set_system_language(fab::system_language_for(variant));

    fab::hle::set_cfg_username(fab::hle::read_ini_username(dirs.config_file));

    fab::hle::set_pad_source(&fab::input_snapshot);
}

// The guest's main thread is kernel thread 1 at priority 0x30 (the brief's main-thread rule).
GuestFunc g_real_entry = nullptr;

void adopted_entry(CPUContext* c) {
    static fab::kern::KThread main_thread{};
    main_thread.id = 1;
    main_thread.priority = 0x30;
    main_thread.processor = 0;

    // The guest must run on the KThread's own CPUContext, so adopt a copy of
    // the incoming context into it before switching to that thread.
    main_thread.ctx = *c;

    fab::kern::Scheduler::get().adopt_current(&main_thread);

    g_real_entry(&main_thread.ctx);
}

void log_line(const std::string& line, fab::FrameLoop* loop) {
    if (loop != nullptr && line.rfind("UNIMPL", 0) == 0) {
        loop->on_unimpl();
    }
    std::fprintf(stderr, "%s\n", line.c_str());
    std::fflush(stderr);
}

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!parse_args(argc, argv, opt)) {
        std::fprintf(stderr,
                     "usage: %s [--data DIR] [--assets DIR] [--code FILE] [--cache DIR] [--headless] "
                     "[--trace-calls] [--trace-svc] [--frames N] [--strict|--tolerant]\n",
                     argv[0]);
        return 2;
    }
    fab::DataDirs dirs = opt.data ? fab::data_dirs_for_root(*opt.data)
                                  : fab::resolve_data_dirs(exe_dir());
    if (opt.cache) {
        dirs.cache = *opt.cache;
        std::error_code ec;
        std::filesystem::create_directories(dirs.cache, ec);
    }
    const fs::path assets = opt.assets ? *opt.assets : dirs.assets;

    fab::Config cfg;
    if (!fab::load_config(dirs.config_file, cfg))
        std::fprintf(stderr, "warning: cannot read %s, using defaults\n", fab::path_to_utf8(dirs.config_file).c_str());

    fab_trace_calls = opt.trace ? 1 : 0;
    fab::kern::g_trace_svc = opt.trace_svc;
    GuestFunc entry = boot_guest(assets, opt.code);
    if (!entry) return g_boot_exit;

    const bool strict = opt.strict.value_or(opt.headless);
    warn_if_variant_mismatch(cfg.game.variant);
    configure_runtime(dirs, assets, kBuildVariant, strict);
    g_real_entry = entry;

    std::optional<fab::FrameLoop> loop;
    fab::FrameLoop* loop_ptr = nullptr;
    if (opt.headless && opt.frames) {
        loop.emplace(*opt.frames, [](uint32_t h) { return fab::hle::gsp_is_interrupt_event(h); });
        loop_ptr = &*loop;
    }
    fab::install_frame_loop(loop_ptr);
    fab::kern::set_log_sink([loop_ptr](const std::string& line) { log_line(line, loop_ptr); });

    std::atomic<bool> quit{false};
    std::thread vblank([&quit] { fab::vblank_loop(quit); });

    fab::GuestRunner runner;
    runner.start(g_ctx, &adopted_entry);
    int rc = 0;
    if (opt.headless) {
        rc = run_headless(runner);
    } else {
        rc = run_window(cfg, runner, dirs.config_file, exe_dir());
        fab::kern::report_process_stop(FAB_STOP_HALTED, 0, "window closed");
    }

    quit.store(true, std::memory_order_release);
    vblank.join();
    fab::hle::dsp_stop_audio_ticker();
    fab::install_frame_loop(nullptr);
    // Single exit: skip static destructors while guest threads may still be parked.
    std::fflush(stdout);
    std::fflush(stderr);
    std::_Exit(rc);
}
