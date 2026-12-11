// Child process with stdout read as UTF-8 lines, without blocking the UI loop.
// Windows: CreateProcessW with CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW. Other platforms: TODO stub.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace fab {

class ProcessRunner {
public:
    ProcessRunner() = default;
    ~ProcessRunner();
    ProcessRunner(const ProcessRunner&) = delete;
    ProcessRunner& operator=(const ProcessRunner&) = delete;

    // argv[0] is the program. All strings are UTF-8. Returns false if the process did not start.
    bool start(const std::vector<std::string>& argv, const std::filesystem::path& cwd = {});

    // Complete stdout lines available now, without "\n" or "\r\n". Never blocks.
    // After the process exits, the remaining output is still returned by later calls.
    std::vector<std::string> read_lines();

    // True once the process has exited and code holds its exit code. After a stop() grace period
    // has run out it kills the process tree and reports the exit code then.
    bool try_wait(int& code);

    bool running() const { return started_ && !exited_; }
    std::uint32_t pid() const { return pid_; }

    // Ctrl-Break to the process group, then taskkill /T /F and TerminateProcess after grace_ms.
    void stop(std::uint32_t grace_ms = 5000);

private:
    void close_handles();
    void pump_output();

    bool started_ = false;
    bool exited_ = false;
    bool eof_ = false;
    bool stop_requested_ = false;
    int exit_code_ = -1;
    std::uint32_t pid_ = 0;
    std::uint64_t stop_deadline_ms_ = 0;
    std::string buffer_;
#ifdef _WIN32
    HANDLE process_ = nullptr;
    HANDLE thread_ = nullptr;
    HANDLE pipe_ = nullptr;
#endif
};

}  // namespace fab
