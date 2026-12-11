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

void kill_tree(std::uint32_t pid) {
    std::wstring cmd = L"taskkill /T /F /PID " + std::to_wstring(pid);
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                       nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    }
}

}  // namespace

ProcessRunner::~ProcessRunner() {
    close_handles();
}

void ProcessRunner::close_handles() {
    if (pipe_)    { ::CloseHandle(pipe_);    pipe_ = nullptr; }
    if (thread_)  { ::CloseHandle(thread_);  thread_ = nullptr; }
    if (process_) { ::CloseHandle(process_); process_ = nullptr; }
}

bool ProcessRunner::start(const std::vector<std::string>& argv, const std::filesystem::path& cwd) {
    if (argv.empty()) return false;
    close_handles();
    buffer_.clear();
    eof_ = false;
    exited_ = false;
    stop_requested_ = false;
    exit_code_ = -1;

    HANDLE rd = nullptr, wr = nullptr;
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    if (!CreatePipe(&rd, &wr, &sa, 0)) return false;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    std::wstring cmd;
    for (const auto& a : argv) {
        if (!cmd.empty()) cmd += L' ';
        cmd += quote_arg(utf8_to_wide(a));
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = nullptr;
    PROCESS_INFORMATION pi{};

    std::wstring dir = cwd.empty() ? L"" : cwd.wstring();
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');

    const BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE,
                                   CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW,
                                   nullptr, dir.empty() ? nullptr : dir.c_str(), &si, &pi);
    CloseHandle(wr);

    if (!ok) {
        CloseHandle(rd);
        return false;
    }

    process_ = pi.hProcess;
    thread_ = pi.hThread;
    pipe_ = rd;
    pid_ = static_cast<std::uint32_t>(pi.dwProcessId);
    started_ = true;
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

void ProcessRunner::stop(std::uint32_t grace_ms) {
    if (!running()) return;
    stop_requested_ = true;
    GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, pid_);  // result ignored
    stop_deadline_ms_ = GetTickCount64() + grace_ms;
}

bool ProcessRunner::try_wait(int& code) {
    if (exited_) { code = exit_code_; return true; }
    if (!started_) return false;
    if (stop_requested_ && GetTickCount64() >= stop_deadline_ms_ &&
        WaitForSingleObject(process_, 0) == WAIT_TIMEOUT) {
        kill_tree(pid_);
        TerminateProcess(process_, 1);
        WaitForSingleObject(process_, 2000);
    }
    if (WaitForSingleObject(process_, 0) == WAIT_OBJECT_0) {
        DWORD c = 0;
        GetExitCodeProcess(process_, &c);
        exit_code_ = static_cast<int>(c);
        exited_ = true;
        pump_output();
        code = exit_code_;
        return true;
    }
    return false;
}

}  // namespace fab

#else  // POSIX: TODO. The launcher is Windows-only for now; these stubs keep the target building.

namespace fab {

ProcessRunner::~ProcessRunner() = default;
void ProcessRunner::close_handles() {}
bool ProcessRunner::start(const std::vector<std::string>&, const std::filesystem::path&) {
    return false;  // TODO(posix): posix_spawn with a pipe for stdout
}
void ProcessRunner::pump_output() {}
std::vector<std::string> ProcessRunner::read_lines() { return {}; }
void ProcessRunner::stop(std::uint32_t) {}
bool ProcessRunner::try_wait(int&) { return false; }

}  // namespace fab

#endif
