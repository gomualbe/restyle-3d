// src/runtime/kernel/kthread.hpp
#ifndef FABSTYLE_RUNTIME_KERNEL_KTHREAD_HPP
#define FABSTYLE_RUNTIME_KERNEL_KTHREAD_HPP

#include <cstdint>

#include "fabstyle/cpu_context.h"

namespace fab {
namespace kern {

/// A kernel thread control block.
///
/// This structure holds only the state that the kernel itself manipulates:
/// identity, scheduling weight, affinity and the saved CPU context used when
/// the thread is swapped in or out.  The host (OS) thread backing a KThread
/// and its wait/blocking state are owned by the Scheduler and are deliberately
/// not represented here.
struct KThread {
    uint32_t id;        ///< Unique kernel thread identifier.
    int32_t priority;   ///< Scheduling priority (higher value = more urgent).
    int processor;      ///< Processor this thread is currently bound to.
    CPUContext ctx;     ///< Saved architectural CPU context.
    uint32_t mxcsr;     ///< Saved MXCSR control/status register state.
};

/// Saves the current floating-point environment and returns its MXCSR value.
uint32_t kthread_capture_fp_env();

/// Restores a previously captured floating-point environment from @p mxcsr.
void kthread_restore_fp_env(uint32_t mxcsr);

}  // namespace kern
}  // namespace fab

#endif  // FABSTYLE_RUNTIME_KERNEL_KTHREAD_HPP
