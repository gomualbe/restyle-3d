#include "launcher/process.hpp"

#ifdef _WIN32

#include <windows.h>
#include <cstdint>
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

bool ProcessRunner::start(const std::vector<std::string>& argv, const std::filesystem::path& cwd) {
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

    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                        nullptr, dir.empty() ? nullptr : dir.c_str(), &si, &pi)) {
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

#else  // POSIX: TODO. The launcher is Windows-only for now; these stubs keep the target building.

namespace fab {

ProcessRunner::~ProcessRunner() = default;
void ProcessRunner::close_handles() {}
void ProcessRunner::close_stdin() {}
bool ProcessRunner::start(const std::vector<std::string>&, const std::filesystem::path&) {
    return false;  // TODO(posix): posix_spawn with pipes and a process group
}
void ProcessRunner::pump_output() {}
std::vector<std::string> ProcessRunner::read_lines() { return {}; }
bool ProcessRunner::running() { return false; }
void ProcessRunner::stop(std::uint32_t) {}
void ProcessRunner::kill_now(std::uint32_t) {}
bool ProcessRunner::try_wait(int&) { return false; }

}  // namespace fab

#endif
