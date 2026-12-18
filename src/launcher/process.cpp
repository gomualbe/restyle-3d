#include "launcher/process.hpp"

#ifdef _WIN32

#include <windows.h>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fab {
namespace {

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

std::wstring quote_arg(const std::wstring& arg) {
    if (arg.empty()) return L"\"\"";
    bool need = false;
    for (wchar_t c : arg) if (c == L' ' || c == L'\t' || c == L'"') { need = true; break; }
    if (!need) return arg;
    std::wstring out = L"\"";
    size_t i = 0;
    while (i < arg.size()) {
        size_t bs = 0;
        while (i + bs < arg.size() && arg[i + bs] == L'\\') ++bs;
        if (i + bs == arg.size()) { out.append(bs * 2, L'\\'); i += bs; }
        else if (arg[i + bs] == L'"') { out.append(bs * 2 + 1, L'\\'); out.push_back(L'"'); i += bs + 1; }
        else { out.append(bs, L'\\'); out.push_back(arg[i + bs]); i += bs + 1; }
    }
    out.push_back(L'"');
    return out;
}

}  // namespace

ProcessRunner::~ProcessRunner() {
    kill_now(3000);
    close_handles();
}

void ProcessRunner::close_handles() {
    if (pipe_)      { CloseHandle(pipe_);      pipe_ = nullptr; }
    if (thread_)    { CloseHandle(thread_);    thread_ = nullptr; }
    if (process_)   { CloseHandle(process_);   process_ = nullptr; }
    if (stdin_wr_)  { CloseHandle(stdin_wr_);  stdin_wr_ = nullptr; }
    if (job_)       { CloseHandle(job_);       job_ = nullptr; }  // KILL_ON_JOB_CLOSE ends leftovers
}

bool ProcessRunner::start(const std::vector<std::string>& argv, const std::filesystem::path& cwd,
                          const std::vector<std::pair<std::string, std::string>>& env) {
    if (argv.empty()) return false;
    close_handles();
    buffer_.clear();
    eof_ = exited_ = stop_requested_ = false; exit_code_ = -1; started_ = false;

    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE out_rd = nullptr, out_wr = nullptr, in_rd = nullptr, in_wr = nullptr;
    if (!CreatePipe(&out_rd, &out_wr, &sa, 0)) { CloseHandle(out_rd); return false; }
    if (!CreatePipe(&in_rd, &in_wr, &sa, 0)) { CloseHandle(out_rd); CloseHandle(out_wr); return false; }
    SetHandleInformation(out_rd, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(in_wr, HANDLE_FLAG_INHERIT, 0);

    std::wstring cmd;
    for (const auto& a : argv) { if (!cmd.empty()) cmd += L' '; cmd += quote_arg(utf8_to_wide(a)); }
    STARTUPINFOW si{};
    si.cb = sizeof(si); si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out_wr; si.hStdError = out_wr; si.hStdInput = in_rd;
    PROCESS_INFORMATION pi{};
    const std::wstring dir = cwd.empty() ? L"" : cwd.wstring();
    std::vector<wchar_t> buf(cmd.begin(), cmd.end()); buf.push_back(L'\0');

    // env overrides: set in our environment around CreateProcessW (the child copies it), then restored.
    std::vector<std::pair<std::wstring, std::optional<std::wstring>>> saved;
    for (const auto& kv : env) {
        const std::wstring name = utf8_to_wide(kv.first);
        std::wstring old(32768, L'\0');
        const DWORD n = GetEnvironmentVariableW(name.c_str(), old.data(), static_cast<DWORD>(old.size()));
        if (n > 0 && n < old.size()) { old.resize(n); saved.emplace_back(name, old); }
        else saved.emplace_back(name, std::nullopt);
        SetEnvironmentVariableW(name.c_str(), utf8_to_wide(kv.second).c_str());
    }
    const BOOL created = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE,
                                        CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr,
                                        dir.empty() ? nullptr : dir.c_str(), &si, &pi);
    for (auto it = saved.rbegin(); it != saved.rend(); ++it)
        SetEnvironmentVariableW(it->first.c_str(), it->second ? it->second->c_str() : nullptr);
    if (!created) {
        CloseHandle(out_wr); CloseHandle(in_rd);
        CloseHandle(out_rd); CloseHandle(in_wr); return false;
    }
    CloseHandle(out_wr); CloseHandle(in_rd);

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info)) ||
        !AssignProcessToJobObject(job, pi.hProcess)) {
        TerminateProcess(pi.hProcess, 1); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
        CloseHandle(out_rd); CloseHandle(in_wr); if (job) CloseHandle(job); return false;
    }

    ResumeThread(pi.hThread);
    process_ = pi.hProcess; thread_ = pi.hThread; pipe_ = out_rd; stdin_wr_ = in_wr; job_ = job;
    pid_ = pi.dwProcessId; started_ = true;
    return true;
}

void ProcessRunner::close_stdin() {
    if (stdin_wr_) { CloseHandle(stdin_wr_); stdin_wr_ = nullptr; }
}

bool ProcessRunner::running() {
    if (!started_ || exited_) return false;
    if (WaitForSingleObject(process_, 0) == WAIT_OBJECT_0) return false;
    return true;
}

void ProcessRunner::stop(std::uint32_t grace_ms) {
    if (!running()) return;
    stop_requested_ = true;
    close_stdin();
    stop_deadline_ms_ = GetTickCount64() + grace_ms;
}

void ProcessRunner::kill_now(std::uint32_t wait_ms) {
    if (!started_ || exited_) return;
    if (job_) TerminateJobObject(job_, 1);
    else      TerminateProcess(process_, 1);
    WaitForSingleObject(process_, wait_ms);
}

bool ProcessRunner::try_wait(int& code) {
    if (exited_) { code = exit_code_; return true; }
    if (!started_) return false;
    if (stop_requested_ && GetTickCount64() >= stop_deadline_ms_) kill_now(2000);
    if (WaitForSingleObject(process_, 0) != WAIT_OBJECT_0) return false;
    DWORD c = 0;
    GetExitCodeProcess(process_, &c);
    exit_code_ = static_cast<int>(c);
    exited_ = true;
    pump_output();
    code = exit_code_;
    return true;
}

void ProcessRunner::pump_output() {
    if (!pipe_ || eof_) return;
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(pipe_, nullptr, 0, nullptr, &avail, nullptr)) { eof_ = true; break; }
        if (avail == 0) break;
        char tmp[4096];
        DWORD want = avail < sizeof(tmp) ? avail : static_cast<DWORD>(sizeof(tmp));
        DWORD got = 0;
        if (!ReadFile(pipe_, tmp, want, &got, nullptr) || got == 0) { eof_ = true; break; }
        buffer_.append(tmp, got);
    }
}


}  // namespace fab

#else  // POSIX (macOS): posix_spawn in a new process group; the group is killed on stop/kill.

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

extern char** environ;

namespace fab {
namespace {

std::uint64_t now_ms() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

int decode_status(int st) {
    if (WIFEXITED(st)) return WEXITSTATUS(st);
    if (WIFSIGNALED(st)) return 128 + WTERMSIG(st);
    return -1;
}

}  // namespace

ProcessRunner::~ProcessRunner() {
    if (running()) kill_now(3000);
    close_handles();
}

void ProcessRunner::close_handles() {
    if (out_fd_ >= 0) { ::close(out_fd_); out_fd_ = -1; }
    close_stdin();
}

void ProcessRunner::close_stdin() {
    if (in_fd_ >= 0) { ::close(in_fd_); in_fd_ = -1; }
}

bool ProcessRunner::start(const std::vector<std::string>& argv, const std::filesystem::path& cwd,
                          const std::vector<std::pair<std::string, std::string>>& env) {
    if (argv.empty()) return false;
    close_handles();
    buffer_.clear();
    eof_ = exited_ = stop_requested_ = false; exit_code_ = -1; started_ = false; pid_ = 0;

    // Environment: ours, with each override replacing or adding NAME=VALUE.
    std::vector<std::string> env_strings;
    for (char** e = environ; e && *e; ++e) {
        const std::string entry = *e;
        bool overridden = false;
        for (const auto& kv : env)
            if (entry.size() > kv.first.size() && entry.compare(0, kv.first.size(), kv.first) == 0 &&
                entry[kv.first.size()] == '=') { overridden = true; break; }
        if (!overridden) env_strings.push_back(entry);
    }
    for (const auto& kv : env) env_strings.push_back(kv.first + "=" + kv.second);
    std::vector<char*> envp;
    for (auto& e : env_strings) envp.push_back(e.data());
    envp.push_back(nullptr);

    std::vector<std::string> args = argv;
    std::vector<char*> cargv;
    for (auto& a : args) cargv.push_back(a.data());
    cargv.push_back(nullptr);

    int out_pipe[2], in_pipe[2];
    if (::pipe(out_pipe) != 0) return false;
    if (::pipe(in_pipe) != 0) { ::close(out_pipe[0]); ::close(out_pipe[1]); return false; }
    // Parent ends never leak into other children.
    ::fcntl(out_pipe[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(in_pipe[1], F_SETFD, FD_CLOEXEC);

    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, in_pipe[0], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&fa, out_pipe[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&fa, out_pipe[1], STDERR_FILENO);
    posix_spawn_file_actions_addclose(&fa, in_pipe[0]);
    posix_spawn_file_actions_addclose(&fa, out_pipe[1]);
    const std::string dir = cwd.empty() ? std::string() : cwd.string();
    if (!dir.empty()) posix_spawn_file_actions_addchdir_np(&fa, dir.c_str());

    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attr, 0);  // the child leads a new group: killpg reaches grandchildren

    pid_t pid = 0;
    const bool has_slash = std::strchr(cargv[0], '/') != nullptr;
    const int err = has_slash ? posix_spawn(&pid, cargv[0], &fa, &attr, cargv.data(), envp.data())
                              : posix_spawnp(&pid, cargv[0], &fa, &attr, cargv.data(), envp.data());
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&fa);
    ::close(in_pipe[0]);
    ::close(out_pipe[1]);
    if (err != 0) { ::close(out_pipe[0]); ::close(in_pipe[1]); return false; }

    ::fcntl(out_pipe[0], F_SETFL, ::fcntl(out_pipe[0], F_GETFL, 0) | O_NONBLOCK);
    out_fd_ = out_pipe[0];
    in_fd_ = in_pipe[1];
    pid_ = static_cast<std::uint32_t>(pid);
    started_ = true;
    return true;
}

bool ProcessRunner::running() {
    if (!started_ || exited_) return false;
    int st = 0;
    const pid_t r = ::waitpid(static_cast<pid_t>(pid_), &st, WNOHANG);
    if (r == 0) return true;
    exit_code_ = r > 0 ? decode_status(st) : -1;
    exited_ = true;
    return false;
}

void ProcessRunner::stop(std::uint32_t grace_ms) {
    if (!running()) return;
    stop_requested_ = true;
    close_stdin();
    stop_deadline_ms_ = now_ms() + grace_ms;
}

void ProcessRunner::kill_now(std::uint32_t wait_ms) {
    if (!started_ || exited_) return;
    ::killpg(static_cast<pid_t>(pid_), SIGKILL);
    const std::uint64_t deadline = now_ms() + wait_ms;
    do {
        if (!running()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (now_ms() < deadline);
}

bool ProcessRunner::try_wait(int& code) {
    if (exited_) { pump_output(); code = exit_code_; return true; }
    if (!started_) return false;
    if (stop_requested_ && now_ms() >= stop_deadline_ms_) kill_now(2000);
    if (running()) return false;
    pump_output();
    code = exit_code_;
    return true;
}

void ProcessRunner::pump_output() {
    if (out_fd_ < 0 || eof_) return;
    char tmp[4096];
    for (;;) {
        const ssize_t got = ::read(out_fd_, tmp, sizeof(tmp));
        if (got > 0) { buffer_.append(tmp, static_cast<size_t>(got)); continue; }
        if (got < 0 && errno == EINTR) continue;
        if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        eof_ = true;  // 0: every writer closed; other errors: give up on the pipe
        break;
    }
}

}  // namespace fab

#endif  // _WIN32

namespace fab {

std::vector<std::string> ProcessRunner::read_lines() {
    pump_output();
    std::vector<std::string> out;
    for (size_t pos = buffer_.find('\n'); pos != std::string::npos; ) {
        std::string line = buffer_.substr(0, pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(std::move(line));
        buffer_.erase(0, pos + 1);
        pos = buffer_.find('\n');
    }
    if (eof_ && !buffer_.empty()) {
        std::string tail = buffer_;
        if (!tail.empty() && tail.back() == '\r') tail.pop_back();
        out.push_back(std::move(tail));
        buffer_.clear();
    }
    return out;
}

}  // namespace fab
