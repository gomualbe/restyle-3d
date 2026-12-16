// Child process with stdout read as UTF-8 lines, without blocking the UI loop.
// Windows: CREATE_SUSPENDED + CREATE_NO_WINDOW, child assigned to a Job Object with
// KILL_ON_JOB_CLOSE so the child and its grandchildren never outlive the runner.
// Cancel = close the child's stdin (build.py --cancel-on-stdin-eof), then TerminateJobObject
// after a grace period. POSIX (macOS): posix_spawn with the child leading a new process group,
// killed with killpg so grandchildren go too; cancel also closes stdin first.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace fab {

class ProcessRunner {
public:
    ProcessRunner() = default;
    // Kills the job (child and grandchildren) if still running, then closes all handles.
    ~ProcessRunner();
    ProcessRunner(const ProcessRunner&) = delete;
    ProcessRunner& operator=(const ProcessRunner&) = delete;

    // argv[0] is the program. All strings are UTF-8. env: NAME, VALUE pairs set (or replaced) for
    // this child only. Returns false if the process did not start.
    bool start(const std::vector<std::string>& argv, const std::filesystem::path& cwd = {},
               const std::vector<std::pair<std::string, std::string>>& env = {});

    // Complete stdout lines available now, without "\n" or "\r\n". Never blocks.
    // After the process exits, the remaining output is still returned by later calls.
    std::vector<std::string> read_lines();

    // True once the process has exited and code holds its exit code. After a stop() grace period
    // has run out it kills the job and reports the exit code then.
    bool try_wait(int& code);

    // True while the child (or the job) is alive. Checks the process handle.
    bool running();
    std::uint32_t pid() const { return pid_; }

    // Cancel: closes the child's stdin now; if it has not exited within grace_ms, try_wait()
    // terminates the job. Non-blocking.
    void stop(std::uint32_t grace_ms = 5000);

    // Terminates the job now and waits up to wait_ms for the child to be gone.
    void kill_now(std::uint32_t wait_ms = 3000);

private:
    void close_handles();
    void close_stdin();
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
    HANDLE pipe_ = nullptr;      // child stdout (read end)
    HANDLE stdin_wr_ = nullptr;  // child stdin (write end); closing it is the cancel signal
    HANDLE job_ = nullptr;
#else
    int out_fd_ = -1;  // child stdout+stderr (read end, non-blocking)
    int in_fd_ = -1;   // child stdin (write end); closing it is the cancel signal
#endif
};

}  // namespace fab
