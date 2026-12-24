#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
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
#else
#include <csignal>
#include <spawn.h>
#include <unistd.h>
extern char** environ;
#endif

#include "launcher/commands.hpp"
#include "launcher/game_log.hpp"
#include "launcher/process.hpp"
#include "platform/utf8path.hpp"
#include "launcher/wizard.hpp"
#include "launcher/zakuro_settings.hpp"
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

int helper_args(int argc, char** argv) {
#ifndef _WIN32
    std::puts(argv[argc - 1]);
    std::fflush(stdout);
#else
    (void)argc; (void)argv;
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

// Prints the value of the variable named by argv[2] (empty line when unset).
int helper_env(int argc, char** argv) {
#ifdef _WIN32
    // Wide read: getenv would give the ANSI code page.
    const wchar_t* w = argc >= 3 ? _wgetenv(fab::path_from_utf8(argv[2]).wstring().c_str()) : nullptr;
    std::puts(w ? path_to_utf8(std::filesystem::path(w)).c_str() : "");
#else
    const char* v = argc >= 3 ? std::getenv(argv[2]) : nullptr;
    std::puts(v ? v : "");
#endif
    std::fflush(stdout);
    return 0;
}

// Runs to exit and collects every line, or gives up after 15 s.
bool run_collect(ProcessRunner& r, std::vector<std::string>& got, int& code) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (std::chrono::steady_clock::now() < deadline) {
        for (auto& line : r.read_lines()) got.push_back(std::move(line));
        if (r.try_wait(code)) {
            for (auto& line : r.read_lines()) got.push_back(std::move(line));
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

#ifndef _WIN32
bool pid_alive(unsigned long pid) { return ::kill(static_cast<pid_t>(pid), 0) == 0; }

// Waits up to 5 s for pid to be gone (a killed grandchild is reaped by launchd/init).
bool pid_gone_soon(unsigned long pid) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        if (!pid_alive(pid)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}
#endif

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
    {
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
    }
}

TEST_CASE("process_runner_env_override") {
    const std::string value = "caf\xc3\xa9 /x y";  // "café /x y"
    ProcessRunner r;
    REQUIRE(r.start({g_self_exe, "--launcher-helper-env", "FAB_TEST_VAR"}, {}, {{"FAB_TEST_VAR", value}}));
    std::vector<std::string> got; int code = -1;
    REQUIRE(run_collect(r, got, code));
    CHECK_EQ(code, 0);
    REQUIRE_EQ(got.size(), 1u);
    CHECK_EQ(got[0], value);
    // Our own environment is unchanged.
    CHECK(std::getenv("FAB_TEST_VAR") == nullptr);
}

TEST_CASE("process_runner_path_with_space_and_accent") {
    // The program itself lives in a folder like "~/Library/Application Support/caf\xc3\xa9".
    const auto dir = make_temp_root("sp") / fab::path_from_utf8("Application Support caf\xc3\xa9");
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto copy = dir / std::filesystem::path(g_self_exe).filename();
    std::filesystem::copy_file(g_self_exe, copy, std::filesystem::copy_options::overwrite_existing, ec);
    REQUIRE_FALSE(ec);
    ProcessRunner r;
    REQUIRE(r.start({path_to_utf8(copy), "--launcher-helper-args", "a b"}, dir));
    std::vector<std::string> got; int code = -1;
    REQUIRE(run_collect(r, got, code));
    CHECK_EQ(code, 0);
    REQUIRE_EQ(got.size(), 1u);
    CHECK_EQ(got[0], "a b");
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

Config config_with(GameVariant v) {
    Config c;
    c.game.variant = v;
    return c;
}

}  // namespace

TEST_CASE("utf8_paths_round_trip_non_ascii") {
    const std::string name = "Niccol\xC3\xB2";
    const std::string cjk  = "\xE6\x97\xA5\xE6\x9C\xAC";
    std::string u = std::string("C:\\Users\\") + name + "\\Desktop\\" + cjk + ".3ds";
    std::filesystem::path p = path_from_utf8(u);
    CHECK(path_to_utf8(p) == u);
    CHECK(path_to_utf8(path_from_utf8(cjk)) == cjk);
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
#else
    unsigned long pid = 0;
    {
        ProcessRunner r; REQUIRE(r.start({g_self_exe, "--launcher-helper-sleep"}));
        bool ready = false; auto dl = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!ready && std::chrono::steady_clock::now() < dl) {
            for (auto& ln : r.read_lines()) if (ln == "ready") ready = true;
            if (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        REQUIRE(ready);
        pid = r.pid();
    }
    CHECK(pid_gone_soon(pid));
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
#else
    ProcessRunner r; REQUIRE(r.start({g_self_exe, "--launcher-helper-sleep"}));
    {
        bool ready = false; auto dl = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!ready && std::chrono::steady_clock::now() < dl) {
            for (auto& ln : r.read_lines()) if (ln == "ready") ready = true;
            if (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        REQUIRE(ready);
    }
    const auto t0 = std::chrono::steady_clock::now(); r.stop(300);
    std::vector<std::string> rest; int code = 0;
    REQUIRE(run_collect(r, rest, code));
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(10));
    CHECK(!r.running());
    CHECK(code == 128 + SIGKILL);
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
#else
    ProcessRunner r; REQUIRE(r.start({g_self_exe, "--launcher-helper-spawn"}));
    unsigned long gpid = 0; bool ready = false;
    auto dl = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while ((!ready || !gpid) && std::chrono::steady_clock::now() < dl) {
        for (auto& ln : r.read_lines()) { if (ln == "ready") ready = true; else if (ln.rfind("grandchild=", 0) == 0) gpid = std::stoul(ln.substr(11)); }
        if (!gpid || !ready) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    REQUIRE(ready); REQUIRE(gpid != 0);
    CHECK(pid_alive(gpid));
    r.kill_now(3000);
    CHECK(!r.running());
    CHECK(pid_gone_soon(gpid));
#endif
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

#ifndef _WIN32
int helper_sleep() {
    std::fputs("ready\n", stdout); std::fflush(stdout);
    std::this_thread::sleep_for(std::chrono::seconds(60));
    return 0;
}

int helper_spawn(const char* self) {
    char* args[] = {const_cast<char*>(self), const_cast<char*>("--launcher-helper-sleep"), nullptr};
    pid_t pid = 0;
    if (posix_spawn(&pid, self, nullptr, nullptr, args, environ) != 0) return 1;
    std::printf("grandchild=%lu\n", static_cast<unsigned long>(pid));
    std::fputs("ready\n", stdout); std::fflush(stdout);
    std::this_thread::sleep_for(std::chrono::seconds(60));
    return 0;
}
#endif

int main(int argc, char** argv) {
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-lines") == 0) return helper_lines();
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-args") == 0) return helper_args(argc, argv);
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-env") == 0) return helper_env(argc, argv);
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-sleep") == 0) return helper_sleep();
#ifdef _WIN32
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-spawn") == 0) return helper_spawn();
#else
    if (argc >= 2 && std::strcmp(argv[1], "--launcher-helper-spawn") == 0) return helper_spawn(argv[0]);
#endif
    g_self_exe = std::filesystem::absolute(argv[0]).string();
    doctest::Context ctx(argc, argv);
    return ctx.run();
}

namespace {

void write_marker(const DataDirs& d, const std::string& lang) {
    std::ofstream out(d.root / "prepared-0.4.5", std::ios::binary | std::ios::trunc);
    out << lang << "\n";
}

// Ready-to-play setup: Jp config with an existing rom and a matching marker.
Config ready_jp(const DataDirs& d, std::filesystem::path& rom_out) {
    Config cfg = config_with(GameVariant::Jp);
    rom_out = d.root / "game.3ds";
    touch(rom_out);
    cfg.game.rom = path_to_utf8(rom_out);
    write_marker(d, "jp");
    return cfg;
}

} // namespace

TEST_CASE("wizard_fresh_needs_dump") {
    auto d = fresh_dirs("wizard-fresh-needs-dump");
    Wizard w(config_with(GameVariant::En), d);

    CHECK(w.start().kind == CommandKind::None);
    CHECK(w.state() == LauncherState::NeedDump);
}

TEST_CASE("wizard_dump_then_language_then_prepare_en") {
    auto d = fresh_dirs("wizard-en-flow");
    Wizard w(config_with(GameVariant::En), d);

    std::filesystem::path rom = d.root / "game.3ds";
    touch(rom);

    CHECK(w.on_dump_chosen(rom).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::ChooseLanguage);
    CHECK(w.config().game.rom == path_to_utf8(rom));

    Config loaded;
    REQUIRE(load_config(d.config_file, loaded));
    CHECK(loaded.game.rom == path_to_utf8(rom));

    Command c = w.on_language_choice(GameVariant::En);
    CHECK(c.kind == CommandKind::Prepare);
    CHECK(c.path == rom);
    CHECK(c.variant == "en");
    CHECK(c.from.empty());
    CHECK(w.busy());
    CHECK(w.state() == LauncherState::Preparing);

    write_marker(d, "en");

    CHECK(w.on_process_exited(0).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);
    CHECK_FALSE(w.busy());

    Command p = w.on_play();
    CHECK(p.kind == CommandKind::Launch);
    CHECK(p.path == rom);
    CHECK(w.state() == LauncherState::Running);

    CHECK(w.on_game_exited(0).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);
}

TEST_CASE("wizard_japanese_choice_prepares_jp") {
    auto d = fresh_dirs("wizard-jp-choice");
    Wizard w(config_with(GameVariant::En), d);

    std::filesystem::path rom = d.root / "game.3ds";
    touch(rom);
    w.on_dump_chosen(rom);

    Command c = w.on_language_choice(GameVariant::Jp);
    CHECK(c.variant == "jp");
    CHECK(w.config().game.variant == GameVariant::Jp);
}

TEST_CASE("every language is prepared as itself") {
    for (int i = 0; i < kVariantCount; ++i) {
        const auto language = static_cast<GameVariant>(i);
        const std::string code = kVariantNames[i].code;
        CAPTURE(code);
        auto d = fresh_dirs("wizard-choice-" + code);
        Wizard w(config_with(GameVariant::En), d);

        std::filesystem::path rom = d.root / "game.3ds";
        touch(rom);
        w.on_dump_chosen(rom);

        Command c = w.on_language_choice(language);
        CHECK(c.variant == code);
        CHECK(w.config().game.variant == language);
        const auto argv = command_argv(c, {});
        const auto at = std::find(argv.begin(), argv.end(), "--language");
        if (language == GameVariant::Jp) {
            CHECK(at == argv.end());
        } else {
            REQUIRE(at != argv.end());
            CHECK(*(at + 1) == code);
        }
    }
}

TEST_CASE("wizard_prepare_wrong_input_returns_to_dump") {
    auto d = fresh_dirs("wizard-wrong-input");
    Wizard w(config_with(GameVariant::En), d);

    std::filesystem::path rom = d.root / "game.3ds";
    touch(rom);
    w.on_dump_chosen(rom);
    w.on_language_choice(GameVariant::Jp);

    Progress e;
    e.phase = "error";
    e.message = "encrypted dump: decrypt it and try again";
    w.on_progress(e);
    CHECK(w.on_process_exited(2).kind == CommandKind::None);

    CHECK(w.state() == LauncherState::NeedDump);
    CHECK(w.error() == "encrypted dump: decrypt it and try again");
    CHECK(w.config().game.rom.empty());
}

TEST_CASE("wizard_prepare_failure_returns_to_language") {
    auto d = fresh_dirs("wizard-download-failure");
    Wizard w(config_with(GameVariant::En), d);

    std::filesystem::path rom = d.root / "game.3ds";
    touch(rom);
    w.on_dump_chosen(rom);
    w.on_language_choice(GameVariant::En);

    Progress e;
    e.phase = "error";
    e.message = "download failed";
    w.on_progress(e);
    CHECK(w.on_process_exited(1).kind == CommandKind::None);

    CHECK(w.state() == LauncherState::ChooseLanguage);
    CHECK(w.error().find("download failed") != std::string::npos);
}

TEST_CASE("wizard_cancel_returns_to_language") {
    auto d = fresh_dirs("wizard-cancel");
    Wizard w(config_with(GameVariant::En), d);

    std::filesystem::path rom = d.root / "game.3ds";
    touch(rom);
    w.on_dump_chosen(rom);
    w.on_language_choice(GameVariant::En);

    w.on_cancel();

    CHECK(w.state() == LauncherState::ChooseLanguage);
    CHECK_FALSE(w.busy());
    CHECK(w.error().empty());
}

TEST_CASE("wizard_missing_rom_after_prepare_needs_dump") {
    auto d = fresh_dirs("wizard-missing-rom");

    std::filesystem::path rom;
    Config cfg = ready_jp(d, rom);

    Wizard w(cfg, d);
    CHECK(w.start().kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);

    REQUIRE(std::filesystem::remove(rom) != 0);

    CHECK(w.on_play().kind == CommandKind::None);
    CHECK(w.state() == LauncherState::NeedDump);
    CHECK_FALSE(w.error().empty());

    Wizard w2(cfg, d);
    CHECK(w2.start().kind == CommandKind::None);
    CHECK(w2.state() == LauncherState::NeedDump);
}

TEST_CASE("wizard_marker_for_other_language_asks_again") {
    auto d = fresh_dirs("wizard-marker-other-lang");

    Config cfg = config_with(GameVariant::En);
    std::filesystem::path rom = d.root / "game.3ds";
    touch(rom);
    cfg.game.rom = path_to_utf8(rom);
    write_marker(d, "jp");

    Wizard w(cfg, d);
    CHECK(w.start().kind == CommandKind::None);
    CHECK(w.state() == LauncherState::ChooseLanguage);
}

TEST_CASE("wizard_game_error_shows_log") {
    auto d = fresh_dirs("wizard-game-error");

    std::filesystem::path rom;
    Config cfg = ready_jp(d, rom);

    Wizard w(cfg, d);
    CHECK(w.start().kind == CommandKind::None);
    REQUIRE(w.state() == LauncherState::Ready);

    CHECK(w.on_play().kind == CommandKind::Launch);
    CHECK(w.on_game_exited(1).kind == CommandKind::None);

    CHECK(w.state() == LauncherState::Error);
    CHECK(w.error().find("1") != std::string::npos);
}

TEST_CASE("argv_prepare_and_launch") {
    const std::string name = "Niccol\xC3\xB2 game";

    LauncherPaths lp{path_from_utf8("C:/app/python/python.exe"),
                     path_from_utf8("C:/app/zakuro/zakuro.exe"),
                     path_from_utf8(std::string("C:/data/") + name)};

    const std::filesystem::path rom = path_from_utf8(std::string("C:/my roms/") + name + ".3ds");
    const std::string data = std::string("C:/data/") + name;
    const std::string rom_path = std::string("C:/my roms/") + name + ".3ds";

    {
        auto a = command_argv(Command{CommandKind::Prepare, rom, "en", {}, {}}, lp);
        std::vector<std::string> expected{"C:/app/python/python.exe", "-I", "-m",
                                          "fabstyle_tools.build",     "prepare",
                                          "--rom",                    rom_path,
                                          "--data",                   data,
                                          "--language", "en",         "--cancel-on-stdin-eof"};
        CHECK(a == expected);
    }

    {
        auto j = command_argv(Command{CommandKind::Prepare, rom, "jp", {}, {}}, lp);
        CHECK(std::find(j.begin(), j.end(), "--language") == j.end());
        REQUIRE_FALSE(j.empty());
        CHECK(j.back() == "--cancel-on-stdin-eof");
    }

    {
        auto l = command_argv(Command{CommandKind::Launch, rom, {}, {}, {"--scale", "2"}}, lp);
        std::vector<std::string> expected{"C:/app/zakuro/zakuro.exe", rom_path, "--data", data,
                                          "--scale",                   "2"};
        CHECK(l == expected);
    }

    CHECK(command_argv(Command{}, lp).empty());
}

TEST_CASE("wizard_launch_flags_follow_video_settings") {
    auto d = fresh_dirs("wizard-launch-flags");

    std::filesystem::path rom;
    Config cfg = ready_jp(d, rom);
    cfg.video.scale = 3;
    cfg.video.window_mode = WindowMode::Fullscreen;

    Wizard w(cfg, d);
    CHECK(w.start().kind == CommandKind::None);
    REQUIRE(w.state() == LauncherState::Ready);

    Command c = w.on_play();
    std::vector<std::string> expected{"--fullscreen", "--scale", "3"};
    CHECK(c.extra == expected);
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


TEST_CASE("wizard_new_dump_drops_old_marker") {
    DataDirs d = fresh_dirs("wizard_new_dump_drops_old_marker");

    std::filesystem::path rom;
    Config cfg = ready_jp(d, rom);

    Wizard w(cfg, d);
    w.start();
    CHECK(w.state() == LauncherState::Ready);

    REQUIRE(std::filesystem::remove(rom));

    w.on_play();
    CHECK(w.state() == LauncherState::NeedDump);

    std::filesystem::path other = d.root / "other.3ds";
    touch(other);

    w.on_dump_chosen(other);
    CHECK(w.state() == LauncherState::ChooseLanguage);
    CHECK_FALSE(std::filesystem::exists(d.root / "prepared-0.4.5"));

    Wizard w2(w.config(), d);
    w2.start();
    CHECK(w2.state() == LauncherState::ChooseLanguage);
}

// Zakuro settings merge (written by qwen4-35b-a3b).
TEST_CASE("zakuro_settings_replaces_layout") {
    Config cfg;
    cfg.video.layout = ScreenLayout::Side;
    cfg.video.filter = Filter::Linear;
    cfg.audio.master = 80;
    CHECK(merge_zakuro_settings("language = \"english\"\nlayout = \"stacked\"\nscale = 2\n", cfg) ==
          "language = \"english\"\nlayout = \"side_by_side\"\nscale = 2\nfilter = \"smooth\"\nvolume = 0.8\nmute = false\n");
}

TEST_CASE("zakuro_settings_keeps_keys_section") {
    Config cfg;
    cfg.video.layout = ScreenLayout::TopOnly;
    cfg.video.filter = Filter::Nearest;
    cfg.audio.master = 0;
    CHECK(merge_zakuro_settings("layout = \"stacked\"\n\n[keys]\na = \"KeyX\"\n", cfg) ==
          "layout = \"top_only\"\n\nfilter = \"nearest\"\nvolume = 0\nmute = true\n[keys]\na = \"KeyX\"\n");
}

TEST_CASE("zakuro_settings_empty_file") {
    Config cfg;
    cfg.video.layout = ScreenLayout::Vertical;
    cfg.video.filter = Filter::Linear;
    cfg.audio.master = 100;
    CHECK(merge_zakuro_settings("", cfg) == "layout = \"stacked\"\nfilter = \"smooth\"\nvolume = 1\nmute = false\n");
}

TEST_CASE("zakuro_settings_no_final_newline_and_crlf") {
    Config cfg;
    cfg.video.layout = ScreenLayout::Vertical;
    cfg.video.filter = Filter::Linear;
    cfg.audio.master = 50;
    CHECK(merge_zakuro_settings("mute = true\r\nscale = 2", cfg) ==
          "mute = false\r\nscale = 2\nlayout = \"stacked\"\nfilter = \"smooth\"\nvolume = 0.5\n");
}

TEST_CASE("zakuro_settings_drops_duplicates_and_ignores_similar_keys") {
    Config cfg;
    cfg.video.layout = ScreenLayout::LargeSmall;
    cfg.video.filter = Filter::Linear;
    cfg.audio.master = 80;
    CHECK(merge_zakuro_settings("layout = \"a\"\nlayouts = 1\nlayout = \"b\"\n", cfg) ==
          "layout = \"large_top\"\nlayouts = 1\nfilter = \"smooth\"\nvolume = 0.8\nmute = false\n");
}

TEST_CASE("zakuro_settings_write_creates_file") {
    const auto dir = std::filesystem::temp_directory_path() / "fab_zakuro_settings_test";
    std::filesystem::remove_all(dir);
    Config cfg;
    cfg.video.layout = ScreenLayout::Side;
    REQUIRE(write_zakuro_settings(dir, cfg));
    std::ifstream in(zakuro_appdata_dir(dir) / "zakuro" / "settings.toml", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(text.find("layout = \"side_by_side\"\n") != std::string::npos);
    in.close();
    std::filesystem::remove_all(dir);
}

// Smooth-movies recompile step (drafted by qwen4-35b-a3b, rewritten by hand: helper and flow fixed).
static std::string read_all(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// Dump + Japanese + prepare exit 0; returns the command that follows the prepare.
static Command prepare_jp(Wizard& w, const DataDirs& d) {
    const auto rom = d.root / "game.3ds";
    touch(rom);
    w.on_dump_chosen(rom);
    w.on_language_choice(GameVariant::Jp);
    write_marker(d, "jp");
    return w.on_process_exited(0);
}

static void write_text(const std::filesystem::path& p, const char* text) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

TEST_CASE("wizard_prepare_then_recompile_when_missing") {
    auto d = fresh_dirs("wizard-recompile-missing");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    const Command c = prepare_jp(w, d);
    CHECK(c.kind == CommandKind::Recompile);
    CHECK(c.path == d.root / "game.3ds");
    CHECK(c.from == Wizard::recompiled_dir(d));
    CHECK(w.state() == LauncherState::Preparing);
    CHECK(w.active_command() == CommandKind::Recompile);
}

TEST_CASE("wizard_recompile_success_writes_marker_and_cleans") {
    auto d = fresh_dirs("wizard-recompile-success");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    REQUIRE(prepare_jp(w, d).kind == CommandKind::Recompile);
    const auto r = Wizard::recompiled_dir(d);
    for (const char* n : {"a.c", "a.o", "x.dll", "x.hints"}) write_text(r / n, "x");

    CHECK(w.on_process_exited(0).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);
    CHECK(w.recompiled_current());
    CHECK(read_all(d.root / "recompiled.txt") == "v1\n");
    CHECK(std::filesystem::exists(r / "x.dll"));
    CHECK(std::filesystem::exists(r / "x.hints"));
    CHECK_FALSE(std::filesystem::exists(r / "a.c"));
    CHECK_FALSE(std::filesystem::exists(r / "a.o"));
}

TEST_CASE("wizard_recompile_success_keeps_dylib_no_loop") {
    auto d = fresh_dirs("wizard-recompile-dylib-keep");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    REQUIRE(prepare_jp(w, d).kind == CommandKind::Recompile);
    const auto r = Wizard::recompiled_dir(d);
    for (const char* n : {"a.c", "x.dylib"}) write_text(r / n, "x");
    CHECK(w.on_process_exited(0).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);
    CHECK(std::filesystem::exists(r / "x.dylib"));
    CHECK(w.recompiled_current());
}

TEST_CASE("wizard_recompile_success_without_library_does_not_loop") {
    auto d = fresh_dirs("wizard-recompile-nolib");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    REQUIRE(prepare_jp(w, d).kind == CommandKind::Recompile);
    CHECK(w.on_process_exited(0).kind == CommandKind::None);  // no library written
    CHECK(w.state() == LauncherState::Ready);
}

TEST_CASE("wizard_prepare_skips_recompile_when_current") {
    auto d = fresh_dirs("wizard-recompile-current");
    write_text(d.root / "recompiled.txt", "v1\n");
    write_text(Wizard::recompiled_dir(d) / "x.dll", "x");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    CHECK(prepare_jp(w, d).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);
}

TEST_CASE("wizard_stale_marker_triggers_recompile") {
    auto d = fresh_dirs("wizard-recompile-stale");
    write_text(d.root / "recompiled.txt", "v0\n");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    CHECK(prepare_jp(w, d).kind == CommandKind::Recompile);
}

TEST_CASE("wizard_recompile_failure_sets_error_no_marker") {
    auto d = fresh_dirs("wizard-recompile-failure");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    REQUIRE(prepare_jp(w, d).kind == CommandKind::Recompile);

    CHECK(w.on_process_exited(1).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Error);
    CHECK(w.error().find("Making movies smooth failed") != std::string::npos);
    CHECK(w.log_path() == d.root / "logs" / "recompile.log");
    CHECK_FALSE(std::filesystem::exists(d.root / "recompiled.txt"));
    CHECK(w.start().kind == CommandKind::None);  // Back: no retry in this session
    CHECK(w.state() == LauncherState::Ready);
}

TEST_CASE("wizard_skip_recompile_goes_ready") {
    auto d = fresh_dirs("wizard-recompile-skip");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    REQUIRE(prepare_jp(w, d).kind == CommandKind::Recompile);
    w.on_skip_recompile();
    CHECK(w.state() == LauncherState::Ready);
    CHECK_FALSE(w.busy());
    const Command play = w.on_play();
    CHECK(std::find(play.extra.begin(), play.extra.end(), "--recompiled") == play.extra.end());
}

TEST_CASE("wizard_no_compiler_offers_install_or_skip") {
    auto d = fresh_dirs("wizard-recompile-nocc");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    w.set_compiler_available(false);
    CHECK(prepare_jp(w, d).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::NeedCompiler);
    CHECK_FALSE(w.busy());

    w.set_compiler_available(true);  // installed, then "Check again"
    CHECK(w.start().kind == CommandKind::Recompile);
    w.on_skip_recompile();
    w.set_compiler_available(false);
    CHECK(w.start().kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);  // skipped: not asked again this session
}

TEST_CASE("wizard_no_compiler_skip_goes_ready") {
    auto d = fresh_dirs("wizard-recompile-nocc-skip");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    w.set_compiler_available(false);
    prepare_jp(w, d);
    w.on_skip_recompile();
    CHECK(w.state() == LauncherState::Ready);
}

TEST_CASE("wizard_dylib_counts_as_recompiled") {
    auto d = fresh_dirs("wizard-recompile-dylib");
    write_text(d.root / "recompiled.txt", "v1\n");
    write_text(Wizard::recompiled_dir(d) / "x.dylib", "x");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    CHECK(w.recompiled_current());
}

TEST_CASE("wizard_launch_passes_recompiled_dir") {
    auto d = fresh_dirs("wizard-recompile-launch");
    write_text(d.root / "recompiled.txt", "v1\n");
    write_text(Wizard::recompiled_dir(d) / "x.dll", "x");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    REQUIRE(prepare_jp(w, d).kind == CommandKind::None);
    const Command c = w.on_play();
    REQUIRE(c.kind == CommandKind::Launch);
    const auto it = std::find(c.extra.begin(), c.extra.end(), "--recompiled");
    REQUIRE(it != c.extra.end());
    REQUIRE(it + 1 != c.extra.end());
    CHECK(*(it + 1) == path_to_utf8(Wizard::recompiled_dir(d)));
}

TEST_CASE("wizard_no_version_no_recompile") {
    auto d = fresh_dirs("wizard-recompile-off");
    Wizard w(config_with(GameVariant::En), d);
    CHECK(prepare_jp(w, d).kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);
}

TEST_CASE("parse_recompile_line_cases") {
    Progress p;
    REQUIRE(parse_recompile_line("compiled 12 of 77", p));
    CHECK(p.phase == "compile");
    CHECK(p.progress == doctest::Approx(12.0 / 77));
    CHECK(p.message == "Compiled 12 of 77 parts");
    REQUIRE(parse_recompile_line("built C:\\x\\a.dll in 231.9s", p));
    CHECK(p.phase == "done");
    CHECK(p.progress == doctest::Approx(1.0));
    REQUIRE(parse_recompile_line("wrote 79 files", p));
    CHECK(p.phase == "recompile");
    CHECK(p.progress == doctest::Approx(-1.0));
    CHECK(p.message == "wrote 79 files");
    REQUIRE(parse_recompile_line("compiled x of 3", p));
    CHECK(p.phase == "recompile");
    CHECK_FALSE(parse_recompile_line("   ", p));
}

TEST_CASE("argv_recompile") {
    LauncherPaths p;
    p.recomp = "C:/r/3dsrecomp.exe";
    Command c{CommandKind::Recompile, "C:/g/game.3ds", {}, "C:/d/recompiled", {}};
    const auto argv = command_argv(c, p);
    REQUIRE(argv.size() == 4);
    CHECK(argv[1] == "build");
    CHECK(argv[2] == path_to_utf8(std::filesystem::path("C:/g/game.3ds")));
    CHECK(argv[3] == path_to_utf8(std::filesystem::path("C:/d/recompiled")));
}

TEST_CASE("wizard_marker_without_dll_triggers_recompile") {
    auto d = fresh_dirs("wizard-recompile-no-dll");
    write_text(d.root / "recompiled.txt", "v1\n");
    Wizard w(config_with(GameVariant::En), d);
    w.set_recomp_version("v1");
    CHECK(prepare_jp(w, d).kind == CommandKind::Recompile);
}

TEST_CASE("zakuro_env_points_at_our_folder") {
    const std::filesystem::path data = fab::path_from_utf8("/d/Fab Style");
    const auto env = zakuro_env(data);
#ifdef __APPLE__
    CHECK_EQ(env.first, "HOME");
    CHECK_EQ(env.second, path_to_utf8(data / "zakuro-home"));
    CHECK_EQ(zakuro_appdata_dir(data), data / "zakuro-home" / "Library" / "Application Support");
#else
#ifdef _WIN32
    CHECK_EQ(env.first, "APPDATA");
#else
    CHECK_EQ(env.first, "XDG_CONFIG_HOME");
#endif
    CHECK_EQ(env.second, path_to_utf8(data / "zakuro-appdata"));
    CHECK_EQ(zakuro_appdata_dir(data), data / "zakuro-appdata");
#endif
}

TEST_CASE("wizard_language_changed_in_settings_prepares_without_asking") {
    auto d = fresh_dirs("wizard-language-changed");
    Wizard w(config_with(GameVariant::En), d);
    std::filesystem::path rom = d.root / "game.3ds";
    touch(rom);
    w.on_dump_chosen(rom);
    w.on_language_choice(GameVariant::En);
    write_marker(d, "en");
    w.on_process_exited(0);
    REQUIRE(w.state() == LauncherState::Ready);

    w.config().game.variant = GameVariant::Jp;
    Command c = w.on_language_changed();
    CHECK(c.kind == CommandKind::Prepare);
    CHECK(c.variant == "jp");
    CHECK(w.state() == LauncherState::Preparing);
}

TEST_CASE("wizard_language_unchanged_stays_ready") {
    auto d = fresh_dirs("wizard-language-same");
    Wizard w(config_with(GameVariant::En), d);
    std::filesystem::path rom = d.root / "game.3ds";
    touch(rom);
    w.on_dump_chosen(rom);
    w.on_language_choice(GameVariant::En);
    write_marker(d, "en");
    w.on_process_exited(0);

    CHECK(w.on_language_changed().kind == CommandKind::None);
    CHECK(w.state() == LauncherState::Ready);
}
