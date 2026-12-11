#ifndef FABSTYLE_RUNTIME_KERNEL_SCHEDULER_HPP
#define FABSTYLE_RUNTIME_KERNEL_SCHEDULER_HPP

#include <cstdint>
#include <functional>

#include "fabstyle/cpu_context.h"
#include "runtime/kernel/kthread.hpp"

namespace fab {
namespace kern {

class Scheduler {
public:
    static Scheduler& get();

    void reset_for_tests();

    KThread* current();
    void adopt_current(KThread* t);
    void block_current();
    void wake(KThread* t);
    void yield();
    void safe_point();
    void exit_current();

    KThread* spawn(int32_t prio, int processor, std::function<void(KThread*)> body);
};

}  // namespace kern
}  // namespace fab

extern "C" CPUContext* fab_current_ctx();

#endif  // FABSTYLE_RUNTIME_KERNEL_SCHEDULER_HPP
