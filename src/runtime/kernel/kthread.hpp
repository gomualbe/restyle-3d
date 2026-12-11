#ifndef FABSTYLE_RUNTIME_KERNEL_KTHREAD_HPP
#define FABSTYLE_RUNTIME_KERNEL_KTHREAD_HPP

#include <cstdint>

#include "fabstyle/cpu_context.h"

namespace fab {
namespace kern {

/// Kernel thread control block: everything the kernel needs to suspend,
/// resume and schedule a single thread of execution.
struct KThread {
  uint32_t id = 0;                 ///< unique kernel thread identifier
  int32_t priority = 0x3F;         ///< scheduling priority: LOWER numeric value = HIGHER priority (3DS app range 0x18-0x3F)
  int processor = 0;               ///< processor the thread is bound to
  CPUContext ctx{};                ///< saved architectural CPU context (zero-initialised)
  uint32_t mxcsr = 0x1F80;         ///< saved MXCSR (power-on default: all FP exceptions masked)
};

/// Captures the current floating-point environment into a KThread.
/// Reads the live MXCSR register and returns its value so it can be stored in
/// `KThread::mxcsr` before the thread is descheduled.
/// \return The MXCSR control/status word captured from the running processor.
uint32_t kthread_capture_fp_env();

/// Restores a previously captured floating-point environment onto the current
/// processor by loading the given value into the MXCSR register.
/// Typically called on thread resume with `KThread::mxcsr`.
/// \param mxcsr The MXCSR control/status word to load (e.g. 0x1F80).
void kthread_restore_fp_env(uint32_t mxcsr);

}  // namespace kern
}  // namespace fab

#endif  // FABSTYLE_RUNTIME_KERNEL_KTHREAD_HPP
