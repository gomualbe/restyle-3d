#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"

namespace fab {

enum class GuestState { Running, Halted, Faulted };

struct GuestStatus {
    GuestState state = GuestState::Running;
    int exit_code = 0;    // 0 halt, 4 unimplemented/thumb, 5 guest fault
    std::string message;  // halt: "SVC 0x.. at 0x.."; fault: "GUEST FAULT ..."
};

// Runs guest code on its own thread. The guest ends by fab_guest_stop (halt or fault): the
// thread longjmps back to run(), which records the status. Generated code and the dispatch path
// hold no C++ objects with destructors between that setjmp and longjmp (see guest_control.h).
// pause() is cooperative: the guest blocks at its next safe point (svc, indirect dispatch).
class GuestRunner {
public:
    GuestRunner() = default;
    GuestRunner(const GuestRunner&) = delete;
    GuestRunner& operator=(const GuestRunner&) = delete;
    ~GuestRunner();  // resumes a paused guest, then joins

    void start(CPUContext& ctx, GuestFunc entry);
    void join();
    GuestStatus status() const;

    void pause();
    void resume();
    bool paused() const;

private:
    void run(CPUContext* ctx, GuestFunc entry);
    void set_status(GuestState state, int exit_code, const char* msg);
    void wait_while_paused();
    static void on_stop(int kind, int exit_code, const char* msg, void* user);
    static void on_process_stop(int kind, int exit_code, const char* msg);
    static void on_safe_point();

    std::thread thread_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::atomic<bool> paused_{false};
    GuestStatus status_;  // guarded by mu_
};

// Returns the calling host thread's kernel-thread CPU context, or fallback when it is not a guest thread.
CPUContext* current_guest_ctx(CPUContext* fallback);

}  // namespace fab
