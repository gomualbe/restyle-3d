#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include "launcher/process.hpp"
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
    SUBCASE("assets + patch + cache -> ready, nothing to do") {
        DataDirs d = fresh_dirs("skip_en");
        make_assets(d);
        make_patch(d);
        make_cache(d, "en");
        Wizard w(config_with(GameVariant::En), d);
        CHECK(w.start().kind == CommandKind::None);
        CHECK(w.state() == LauncherState::Ready);
    }

    SUBCASE("jp needs no patch -> ready") {
        DataDirs d2 = fresh_dirs("skip_jp");
        make_assets(d2);
        make_cache(d2, "jp");
        Wizard w2(config_with(GameVariant::Jp), d2);
        CHECK(w2.start().kind == CommandKind::None);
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
    CHECK(w.start().kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);

    Command c = w.on_play();
    CHECK(c.kind == CommandKind::Launch);
    CHECK(w.state() == LauncherState::Running);

    // Case 1: exit code 3, same variant -> relaunch existing exe.
    c = w.on_game_exited(3, config_with(GameVariant::En));
    CHECK(c.kind == CommandKind::Launch);
    CHECK(c.path == w.game_exe());
    CHECK(w.state() == LauncherState::Running);

    // Case 2: exit code 3, variant changed to jp (jp cache exists) -> relaunch.
    c = w.on_game_exited(3, config_with(GameVariant::Jp));
    CHECK(c.kind == CommandKind::Launch);
    CHECK(c.path.string().find("jp") != std::string::npos);
    CHECK(w.state() == LauncherState::Running);

    // Case 3: variant changed with no jp cache -> rebuild.
    DataDirs d2 = fresh_dirs("restart_nojp");
    make_assets(d2); make_patch(d2); make_cache(d2, "en");
    Wizard w2(config_with(GameVariant::En), d2);
    w2.start(); w2.on_play();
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

int main(int argc, char** argv) {
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-lines") == 0) return helper_lines();
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-args") == 0) return helper_args();
    g_self_exe = std::filesystem::absolute(argv[0]).string();
    doctest::Context ctx(argc, argv);
    return ctx.run();
}
