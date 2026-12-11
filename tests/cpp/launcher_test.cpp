#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <filesystem>
#include <iterator>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include "launcher/commands.hpp"
#include "launcher/game_log.hpp"
#include "launcher/process.hpp"
#include "platform/utf8path.hpp"
#include "launcher/wizard.hpp"
#include "platform/paths.hpp"
#include "platform/config.hpp"

using namespace fab;

namespace {

std::string g_self_exe;

std::filesystem::path make_temp_root(const std::string& name) {
    auto p = std::filesystem::temp_directory_path() / ("fab_launcher_" + name);
    std::error_code ec;
    if (std::filesystem::exists(p)) std::filesystem::remove_all(p, ec);
    std::filesystem::create_directories(p, ec);
    return p;
}

void touch(const std::filesystem::path& p) {
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.close();
}

int helper_lines() {
    for (const char* line : {"one\n", "two\n", "three\n"}) {
        std::fputs(line, stdout);
        std::fflush(stdout);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    return 0;
}

int helper_args() {
#ifdef _WIN32
    wchar_t* raw = ::GetCommandLineW();
    int argc_w = 0;
    if (wchar_t** argv_w = ::CommandLineToArgvW(raw, &argc_w)) {
        std::string last;
        if (argc_w > 0) {
            const wchar_t* w = argv_w[argc_w - 1];
            int n = ::WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
            if (n > 1) {
                last.resize(static_cast<size_t>(n - 1));
                ::WideCharToMultiByte(CP_UTF8, 0, w, -1, last.data(), n, nullptr, nullptr);
            }
        }
        ::LocalFree(argv_w);
        std::fwrite(last.data(), 1, last.size(), stdout);
        std::fputc('\n', stdout);
        std::fflush(stdout);
    }
#endif
    return 0;
}

}  // namespace

TEST_CASE("process_runner_reads_lines_incrementally") {
    fab::ProcessRunner r;
    REQUIRE(r.start({g_self_exe, "--launcher-helper-lines"}));

    std::vector<std::string> got;
    int batches = 0;
    int code = -1;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    bool exited = false;
    while (std::chrono::steady_clock::now() < deadline) {
        if (auto batch = r.read_lines(); !batch.empty()) {
            for (auto& line : batch) got.push_back(std::move(line));
            ++batches;
        }
        exited = r.try_wait(code);
        if (exited) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    REQUIRE(exited);

    for (auto& line : r.read_lines()) got.push_back(std::move(line));

    CHECK_EQ(code, 0);
    REQUIRE_EQ(got.size(), 3u);
    CHECK_EQ(got[0], "one");
    CHECK_EQ(got[1], "two");
    CHECK_EQ(got[2], "three");
    CHECK_GE(batches, 2);
}

TEST_CASE("process_runner_unicode_args") {
#ifdef _WIN32
    const std::string arg = "A\xc3\xa7\xc3\xa3o \xe6\x97\xa5\xe6\x9c\xac \xe2\x9c\x93";  // "Ação 日本 ✓"
    fab::ProcessRunner r;
    REQUIRE(r.start({g_self_exe, "--launcher-helper-args", arg}));

    std::vector<std::string> got;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    int code = 0;
    bool done = false;
    while (!done && std::chrono::steady_clock::now() < deadline) {
        for (const auto& line : r.read_lines()) got.push_back(line);
        done = r.try_wait(code);
        if (!done) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    REQUIRE(done);
    for (const auto& line : r.read_lines()) got.push_back(line);

    REQUIRE_EQ(got.size(), 1u);
    CHECK_EQ(got[0], arg);
#else
    SUCCEED("unicode argv round-trip is Windows-only");
#endif
}

TEST_CASE("parse_progress_line_decodes_json_escapes") {
    const std::string line = R"({"phase":"error","failed_phase":"patch","progress":1.0,"message":"caf\u00e9 \u65e5 \"quoted\"","log":"C:\\data\\logs\\build.log"})";

    Progress p;
    REQUIRE(parse_progress_line(line, p));
    CHECK_EQ(p.phase, "error");
    CHECK_EQ(p.failed_phase, "patch");
    CHECK_EQ(p.progress, doctest::Approx(1.0));
    CHECK_EQ(p.message, "caf\xc3\xa9 \xe6\x97\xa5 \"quoted\"");
    CHECK_EQ(p.log, "C:\\data\\logs\\build.log");

    CHECK_FALSE(parse_progress_line("not json", p));
    CHECK_FALSE(parse_progress_line(R"({"progress":0.5})", p));
}

namespace {

DataDirs fresh_dirs(const std::string& name) {
    return data_dirs_for_root(make_temp_root(name));
}

void make_assets(const DataDirs& d) {
    touch(d.assets / "exefs" / "code.bin");
    touch(d.assets / "exheader.json");
}

void make_patch(const DataDirs& d) {
    touch(d.mods / "0004000000071D00" / "exefs" / "code.ips");
}

void make_cache(const DataDirs& d, const std::string& variant) {
    touch(d.cache / variant / "manifest.json");
}

Config config_with(GameVariant v) {
    Config c;
    c.game.variant = v;
    return c;
}

}  // namespace

TEST_CASE("wizard_first_run_full_path") {
    DataDirs d = fresh_dirs("first_run");
    Wizard w(config_with(GameVariant::En), d);

    CHECK(w.start().kind == CommandKind::None);
    CHECK(w.state() == LauncherState::NeedDump);

    Command c = w.on_dump_chosen("game.3ds");
    CHECK(c.kind == CommandKind::Import);
    CHECK(c.path == "game.3ds");
    CHECK(w.busy());

    make_assets(d);
    w.on_process_exited(0);
    CHECK(w.state() == LauncherState::ChoosePatch);

    c = w.on_patch_choice({PatchKind::From, "patch.zip"});
    CHECK(c.kind == CommandKind::PatchFrom);
    CHECK(c.path == "patch.zip");

    make_patch(d);
    c = w.on_process_exited(0);
    CHECK(c.kind == CommandKind::Build);
    CHECK(c.variant == "en");
    CHECK(w.state() == LauncherState::Building);

    Progress p;
    p.phase = "compile";
    p.progress = 0.5;
    p.message = "1/2 units";
    w.on_progress(p);
    CHECK(w.progress().phase == "compile");

    make_cache(d, "en");
    w.on_process_exited(0);
    CHECK(w.state() == LauncherState::Ready);
    CHECK(!w.busy());

    c = w.on_play();
    CHECK(c.kind == CommandKind::Launch);
    CHECK(c.path == w.game_exe());
    CHECK(w.state() == LauncherState::Running);

    w.on_game_exited(0, config_with(GameVariant::En));
    CHECK(w.state() == LauncherState::Ready);
}

TEST_CASE("wizard_skips_steps_when_assets_and_cache_valid") {
    SUBCASE("assets + patch + cache -> build once to verify the cache, then ready") {
        DataDirs d = fresh_dirs("skip_en");
        make_assets(d);
        make_patch(d);
        make_cache(d, "en");
        Wizard w(config_with(GameVariant::En), d);
        CHECK(w.start().kind == CommandKind::Build);
        CHECK(w.state() == LauncherState::Building);
        CHECK(w.on_process_exited(0).kind == CommandKind::None);
        CHECK(w.state() == LauncherState::Ready);
    }

    SUBCASE("jp needs no patch -> build once to verify, then ready") {
        DataDirs d2 = fresh_dirs("skip_jp");
        make_assets(d2);
        make_cache(d2, "jp");
        Wizard w2(config_with(GameVariant::Jp), d2);
        CHECK(w2.start().kind == CommandKind::Build);
        CHECK(w2.on_process_exited(0).kind == CommandKind::None);
        CHECK(w2.state() == LauncherState::Ready);
    }

    SUBCASE("assets + patch but no cache -> build") {
        DataDirs d3 = fresh_dirs("skip_nocache");
        make_assets(d3);
        make_patch(d3);
        Wizard w3(config_with(GameVariant::En), d3);
        Command c = w3.start();
        CHECK(c.kind == CommandKind::Build);
        CHECK(c.variant == "en");
        CHECK(w3.state() == LauncherState::Building);
    }

    SUBCASE("patch missing -> choose patch") {
        DataDirs d4 = fresh_dirs("skip_nopatch");
        make_assets(d4);
        Wizard w4(config_with(GameVariant::En), d4);
        CHECK(w4.start().kind == CommandKind::None);
        CHECK(w4.state() == LauncherState::ChoosePatch);
    }

    SUBCASE("no assets -> need dump") {
        DataDirs d5 = fresh_dirs("skip_noassets");
        Wizard w5(config_with(GameVariant::Jp), d5);
        CHECK(w5.start().kind == CommandKind::None);
        CHECK(w5.state() == LauncherState::NeedDump);
    }
}

TEST_CASE("wizard_patch_download_failure_offers_other_choices") {
    DataDirs d = fresh_dirs("patch_fail");
    make_assets(d);
    Wizard w(config_with(GameVariant::En), d);

    CHECK(w.start().kind == CommandKind::None);
    CHECK(w.state() == LauncherState::ChoosePatch);

    Command c = w.on_patch_choice({PatchKind::Download, {}});
    CHECK(c.kind == CommandKind::PatchDownload);
    CHECK(w.busy());

    Progress p;
    p.phase = "error";
    p.failed_phase = "patch";
    p.message = "download failed: offline";
    w.on_progress(p);

    c = w.on_process_exited(1);
    CHECK(c.kind == CommandKind::None);
    CHECK(w.state() == LauncherState::ChoosePatch);
    CHECK(!w.busy());
    CHECK(w.error().find("download failed") != std::string::npos);

    c = w.on_patch_choice({PatchKind::Japanese, {}});
    CHECK(c.kind == CommandKind::Build);
    CHECK(c.variant == "jp");
    CHECK(w.state() == LauncherState::Building);
}

TEST_CASE("wizard_restart_code_triggers_rebuild_on_variant_change") {
    DataDirs d = fresh_dirs("restart");
    make_assets(d); make_patch(d); make_cache(d, "en"); make_cache(d, "jp");

    Wizard w(config_with(GameVariant::En), d);
    CHECK(w.start().kind == CommandKind::Build);
    CHECK(w.on_process_exited(0).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);

    Command c = w.on_play();
    CHECK(c.kind == CommandKind::Launch);
    CHECK(w.state() == LauncherState::Running);

    // Case 1: exit code 3, same variant -> relaunch existing exe.
    c = w.on_game_exited(3, config_with(GameVariant::En));
    CHECK(c.kind == CommandKind::Launch);
    CHECK(c.path == w.game_exe());
    CHECK(w.state() == LauncherState::Running);

    // Case 2: exit code 3, variant changed to jp (jp cache exists but is not verified yet) ->
    // build.py checks the jp cache first, then the game relaunches.
    c = w.on_game_exited(3, config_with(GameVariant::Jp));
    CHECK(c.kind == CommandKind::Build);
    CHECK(c.variant == "jp");
    c = w.on_process_exited(0);
    CHECK(c.kind == CommandKind::Launch);
    CHECK(c.path.string().find("jp") != std::string::npos);
    CHECK(w.state() == LauncherState::Running);

    // Case 3: variant changed with no jp cache -> rebuild.
    DataDirs d2 = fresh_dirs("restart_nojp");
    make_assets(d2); make_patch(d2); make_cache(d2, "en");
    Wizard w2(config_with(GameVariant::En), d2);
    w2.start(); w2.on_process_exited(0); w2.on_play();
    c = w2.on_game_exited(3, config_with(GameVariant::Jp));
    CHECK(c.kind == CommandKind::Build);
    CHECK(c.variant == "jp");
    CHECK(w2.state() == LauncherState::Building);
}

namespace {

std::string env_or_empty(const char* name) {
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string();
}

std::vector<std::string> e2e_argv(const Command& c, const std::string& data) {
    const std::string python = env_or_empty("FABSTYLE_E2E_PYTHON");
    std::vector<std::string> a{python, "-I", "-m", "fabstyle_tools.build"};
    switch (c.kind) {
        case CommandKind::Import:
            a.insert(a.end(), {"import", "--rom", c.path.u8string(), "--data", data});
            break;
        case CommandKind::PatchDownload:
            a.insert(a.end(), {"patch", "--data", data, "--download"});
            break;
        case CommandKind::PatchFrom:
            a.insert(a.end(), {"patch", "--data", data, "--from", c.path.u8string()});
            break;
        case CommandKind::Build:
            a.insert(a.end(), {"game", "--variant", c.variant, "--data", data,
                               "--sdk", env_or_empty("FABSTYLE_E2E_SDK"),
                               "--toolchain", env_or_empty("FABSTYLE_E2E_TOOLCHAIN")});
            break;
        default:
            return {};
    }
    return a;
}

int run_command(const Command& c, Wizard& w, const std::string& data) {
    ProcessRunner r;
    REQUIRE(r.start(e2e_argv(c, data)));
    auto drain = [&] {
        for (const std::string& l : r.read_lines()) {
            Progress p;
            if (parse_progress_line(l, p)) w.on_progress(p);
        }
    };
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(600);
    while (std::chrono::steady_clock::now() < end) {
        drain();
        int code = 0;
        if (r.try_wait(code)) {
            drain();
            return code;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    r.stop();
    return 124;
}

}  // namespace

TEST_CASE("launcher_e2e_import_then_build_reaches_ready") {
    if (env_or_empty("FABSTYLE_E2E").empty()) {
        MESSAGE("set FABSTYLE_E2E=1 with FABSTYLE_E2E_PYTHON, FABSTYLE_E2E_SDK, "
                "FABSTYLE_E2E_TOOLCHAIN and FABSTYLE_E2E_ROM to run");
        return;
    }

    const std::string rom = env_or_empty("FABSTYLE_E2E_ROM");
    REQUIRE(std::filesystem::exists(rom));

    DataDirs d = fresh_dirs("e2e");
    Wizard w(config_with(GameVariant::Jp), d);
    CHECK(w.start().kind == CommandKind::None);
    REQUIRE(w.state() == LauncherState::NeedDump);

    Command c = w.on_dump_chosen(rom);
    int iterations = 0;
    while (c.kind != CommandKind::None) {
        const int code = run_command(c, w, d.root.u8string());
        CHECK_EQ(code, 0);
        c = w.on_process_exited(code);
        REQUIRE(++iterations < 10);
    }

    CHECK(w.state() == LauncherState::Ready);
    CHECK(std::filesystem::exists(w.game_exe()));
}

TEST_CASE("utf8_paths_round_trip_non_ascii") {
    const std::string name = "Niccol\xC3\xB2";
    const std::string cjk  = "\xE6\x97\xA5\xE6\x9C\xAC";
    std::string u = std::string("C:\\Users\\") + name + "\\Desktop\\" + cjk + ".3ds";
    std::filesystem::path p = path_from_utf8(u);
    CHECK(path_to_utf8(p) == u);
    CHECK(path_to_utf8(path_from_utf8(cjk)) == cjk);
}

TEST_CASE("command_argv_keeps_utf8_bytes_for_import_and_patch") {
    const std::string name = "Niccol\xC3\xB2";
    const std::string cjk  = "\xE6\x97\xA5\xE6\x9C\xAC";
    LauncherPaths lp{path_from_utf8("C:/py/python.exe"), path_from_utf8("C:/tc"), path_from_utf8("C:/sdk"),
                     path_from_utf8(std::string("C:/data/") + name)};

    Command imp{CommandKind::Import,
                path_from_utf8(std::string("C:/roms/") + cjk + ".3ds"), ""};
    auto a = command_argv(imp, lp);
    REQUIRE(a.size() == 10);
    CHECK(a[9] == "--cancel-on-stdin-eof");
    CHECK(a[4] == "import");
    CHECK(a[6] == std::string("C:/roms/") + cjk + ".3ds");
    CHECK(a[8] == std::string("C:/data/") + name);

    Command pf{CommandKind::PatchFrom, std::filesystem::path("C:/zips/patch.zip"), ""};
    auto b = command_argv(pf, lp);
    CHECK(b.back() == "--cancel-on-stdin-eof");

    Command bld{CommandKind::Build, {}, "jp"};
    auto c = command_argv(bld, lp);
    CHECK(c[c.size() - 1] == "--cancel-on-stdin-eof");
    CHECK(c[6] == "jp");

    CHECK(command_argv(Command{}, lp).empty());
}

TEST_CASE("wizard_cancel_download_returns_to_choose_patch") {
    DataDirs d = fresh_dirs("cancel_dl"); make_assets(d);
    Wizard w(config_with(GameVariant::En), d); w.start();
    Command c = w.on_patch_choice({PatchKind::Download, {}});
    CHECK(c.kind == CommandKind::PatchDownload); CHECK(w.busy());
    Progress p; p.phase = "patch"; p.progress = 0.25; p.message = "downloading";
    p.bytes = 100; p.total = 400; w.on_progress(p);
    CHECK(w.progress().bytes == 100); CHECK(w.progress().total == 400);
    w.on_cancel();
    CHECK(w.state() == LauncherState::ChoosePatch); CHECK(!w.busy());
    CHECK(w.error().empty());
    Command again = w.on_patch_choice({PatchKind::From, "patch.zip"});
    CHECK(again.kind == CommandKind::PatchFrom);
}

TEST_CASE("wizard_restart_en_without_patch_goes_to_patch_then_relaunches") {
    DataDirs d = fresh_dirs("restart_nopatch"); make_assets(d); make_patch(d); make_cache(d, "en");
    Wizard w(config_with(GameVariant::En), d);
    CHECK(w.start().kind == CommandKind::Build); CHECK(w.on_process_exited(0).kind == CommandKind::None);
    CHECK(w.on_play().kind == CommandKind::Launch);
    Config next = config_with(GameVariant::En);
    std::filesystem::remove(d.mods / "0004000000071D00" / "exefs" / "code.ips");
    CHECK(w.on_game_exited(3, next).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::ChoosePatch);
    make_patch(d);
    Command c = w.on_patch_choice({PatchKind::Japanese, {}});
    CHECK(c.kind == CommandKind::Build); CHECK(c.variant == "jp");
    CHECK(w.state() == LauncherState::Building);
}

TEST_CASE("wizard_config_is_single_instance_saved_variant_survives") {
    DataDirs d = fresh_dirs("single_cfg");
    make_assets(d);
    Wizard w(config_with(GameVariant::En), d);
    w.start();

    w.on_patch_choice({PatchKind::Japanese, {}});
    CHECK(w.config().game.variant == GameVariant::Jp);

    w.config().audio.master = 33;
    CHECK(save_config(d.config_file, w.config()));

    Config loaded;
    REQUIRE(load_config(d.config_file, loaded));
    CHECK(loaded.game.variant == GameVariant::Jp);
    CHECK(loaded.audio.master == 33);
}

TEST_CASE("parse_progress_line_reads_download_bytes") {
    Progress p;
    REQUIRE(parse_progress_line(R"({"phase":"patch","progress":0.5,"message":"downloading","bytes":169000000,"total":354000000})", p));
    CHECK(p.phase == "patch");
    CHECK(p.bytes == 169000000LL);
    CHECK(p.total == 354000000LL);

    Progress q;
    REQUIRE(parse_progress_line(R"({"phase":"compile","progress":0.1,"message":"x"})", q));
    CHECK(q.bytes == -1);
    CHECK(q.total == -1);
}

#ifdef _WIN32
int helper_sleep() {
    std::fputs("ready\n", stdout); std::fflush(stdout);
    ::Sleep(60000);
    return 0;
}

int helper_spawn() {
    wchar_t path[MAX_PATH * 4];
    GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    const std::wstring cmd = L"\"" + std::wstring(path) + L"\" --launcher-helper-sleep";
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');

    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
        return 1;

    std::printf("grandchild=%lu\n", static_cast<unsigned long>(pi.dwProcessId));
    std::fflush(stdout);
    std::fputs("ready\n", stdout); std::fflush(stdout);
    ::Sleep(60000);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return 0;
}
#endif

TEST_CASE("process_runner_destructor_kills_child") {
#ifdef _WIN32
    HANDLE h = nullptr;
    {
        ProcessRunner r; REQUIRE(r.start({g_self_exe, "--launcher-helper-sleep"}));
        bool ready = false; auto dl = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!ready && std::chrono::steady_clock::now() < dl) {
            for (auto& ln : r.read_lines()) if (ln == "ready") ready = true;
            if (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        REQUIRE(ready);
        h = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(r.pid())); REQUIRE(h != nullptr);
    }
    CHECK(WaitForSingleObject(h, 5000) == WAIT_OBJECT_0); CloseHandle(h);
#endif
}

TEST_CASE("process_runner_stop_kills_after_grace") {
#ifdef _WIN32
    ProcessRunner r; REQUIRE(r.start({g_self_exe, "--launcher-helper-sleep"}));
    bool ready = false; auto dl = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (!ready && std::chrono::steady_clock::now() < dl) {
        for (auto& ln : r.read_lines()) if (ln == "ready") ready = true;
        if (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    REQUIRE(ready);
    auto t0 = std::chrono::steady_clock::now(); r.stop(300);
    int code = 0; bool done = false; dl = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!done && std::chrono::steady_clock::now() < dl) { done = r.try_wait(code); if (!done) std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
    REQUIRE(done); CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(10)); CHECK(!r.running());
#endif
}

TEST_CASE("process_runner_kill_takes_grandchild_too") {
#ifdef _WIN32
    ProcessRunner r; REQUIRE(r.start({g_self_exe, "--launcher-helper-spawn"}));
    unsigned long gpid = 0; bool ready = false; std::vector<std::string> lines;
    auto dl = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while ((!ready || !gpid) && std::chrono::steady_clock::now() < dl) {
        for (auto& ln : r.read_lines()) { lines.push_back(ln); if (ln == "ready") ready = true; else if (ln.rfind("grandchild=", 0) == 0) gpid = std::stoul(ln.substr(11)); }
        if (!gpid || !ready) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    REQUIRE(ready); REQUIRE(gpid != 0);
    HANDLE gh = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(gpid)); REQUIRE(gh != nullptr);
    r.kill_now(3000); CHECK(WaitForSingleObject(gh, 5000) == WAIT_OBJECT_0); CloseHandle(gh);
#endif
}

TEST_CASE("wizard_child_start_failure_reports_error_for_build") {
    DataDirs d = fresh_dirs("start_fail");
    make_assets(d);
    Wizard w(config_with(GameVariant::Jp), d);

    Command c = w.start();
    CHECK(c.kind == CommandKind::Build);
    CHECK(w.state() == LauncherState::Building);

    Command next = w.on_process_exited(127);
    CHECK(next.kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Error);
    CHECK(w.error().find("127") != std::string::npos);
    CHECK(!w.busy());
}

TEST_CASE("progress_log_path_round_trips_utf8_for_display") {
    const std::string name = "Niccol\xC3\xB2";
    const std::string cjk  = "\xE6\x97\xA5\xE6\x9C\xAC";
    const std::string log  = std::string("C:/data/") + name + "/logs/" + cjk + "/build.log";

    DataDirs d = fresh_dirs("log_utf8");
    Wizard w(config_with(GameVariant::Jp), d);

    Progress p;
    p.phase   = "error";
    p.message = "x";
    p.log     = log;
    w.on_progress(p);

    CHECK(path_to_utf8(w.log_path()) == log);
    CHECK(path_to_utf8(path_from_utf8(log)) == log);
}

int main(int argc, char** argv) {
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-lines") == 0) return helper_lines();
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-args") == 0) return helper_args();
#ifdef _WIN32
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-sleep") == 0) return helper_sleep();
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-spawn") == 0) return helper_spawn();
#endif
    g_self_exe = std::filesystem::absolute(argv[0]).string();
    doctest::Context ctx(argc, argv);
    return ctx.run();
}

TEST_CASE("wizard_verifies_cache_once_per_session") {
    DataDirs d = fresh_dirs("verify_once");
    make_assets(d); make_patch(d); make_cache(d, "en");
    Wizard w(config_with(GameVariant::En), d);
    CHECK(w.start().kind == CommandKind::Build);
    CHECK(w.on_process_exited(0).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);
    // Same session: a later start() does not rebuild again.
    CHECK(w.start().kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);
    // A new session verifies the cache again.
    Wizard w2(config_with(GameVariant::En), d);
    CHECK(w2.start().kind == CommandKind::Build);
}

TEST_CASE("progress_title_names_the_running_command") {
    CHECK(progress_title(CommandKind::Import) == "Importing game files");
    CHECK(progress_title(CommandKind::PatchDownload) == "Installing English patch");
    CHECK(progress_title(CommandKind::PatchFrom) == "Installing English patch");
    CHECK(progress_title(CommandKind::Build) == "Building game");
}


TEST_CASE("game_log_captures_process_output") {
    const std::filesystem::path dir = make_temp_root("game_log");
    const std::filesystem::path file = dir / "logs" / "game.log";

    fab::ProcessRunner r;
    REQUIRE(r.start({g_self_exe, "--launcher-helper-lines"}));

    fab::GameLog log;
    REQUIRE(log.open(file, "=== launch ==="));

    int code = -1;
    bool exited = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (std::chrono::steady_clock::now() < deadline) {
        for (const std::string& line : r.read_lines()) {
            log.append(line);
        }
        exited = r.try_wait(code);
        if (exited) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    REQUIRE(exited);

    for (const std::string& line : r.read_lines()) {
        log.append(line);
    }
    log.close();

    std::ifstream in(file, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());

    CHECK_EQ(code, 0);
    CHECK(text == "=== launch ===\none\ntwo\nthree\n");
}
