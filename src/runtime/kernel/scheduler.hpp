#ifndef FABSTYLE_RUNTIME_KERNEL_SCHEDULER_HPP
#define FABSTYLE_RUNTIME_KERNEL_SCHEDULER_HPP

#include <cstdint>
#include <functional>

#include "fabstyle/cpu_context.h"
#include "runtime/kernel/kthread.hpp"

namespace fab {
namespace kern {

// Cooperative, single-lock kernel scheduler.
//
// All mutable kernel object state is guarded by one mutex owned by this class.
// Guest threads run on host threads; the mapping between a KThread and its
// host thread / CPU context is established through adopt_current().
class Scheduler {
 public:
  // Process-wide singleton instance. Created lazily, never destroyed.
  static Scheduler& get();

  // Drops all kernel state (threads, run queues, lock ownership bookkeeping).
  // Intended for test isolation only; must not be called while guest threads
  // are running.
  void reset_for_tests();

  // The KThread bound to the calling host thread, or nullptr when the caller is
  // a plain (non-guest) host thread.
  KThread* current();

  // Makes the calling host thread run as `t`: it becomes Scheduler::current()
  // for this thread and its live MXCSR state is captured into t->mxcsr so that
  // floating-point behaviour survives context switches.
  void adopt_current(KThread* t);

  // Blocks the calling guest thread until it is woken.
  // The caller must NOT hold the kernel lock when invoking this function.
  // Record the wait inside with_kernel_lock() first, then call block_current()
  // outside it: block_current takes the scheduler mutex itself, so calling it
  // from within with_kernel_lock() deadlocks.
  // It releases the lock and sleeps until wake() or wake_locked() targets this
  // thread, returning the reason passed to that wake.
  // If a wake already arrived before this call, it returns immediately with that
  // pending wake's reason and does not sleep.
  // Calling from a non-guest host thread is a bug (asserted).
  uint32_t block_current();

  // Wakes `t`, handing it `reason` for its next block_current() return. Takes
  // the kernel lock internally. Does NOT preempt: callers that want to give way
  // to a higher-priority woken thread must call yield() afterwards.
  void wake(KThread* t, uint32_t reason = 0);

  // Same as wake(), but assumes the caller already holds the kernel lock via
  // with_kernel_lock(). Use this from inside with_kernel_lock() callbacks to
  // avoid recursive locking.
  void wake_locked(KThread* t, uint32_t reason = 0);

  // Runs `fn` while holding the kernel lock. Usable from any host thread,
  // including non-guest threads. Inside `fn`, kernel object state is protected
  // by the scheduler mutex, so use wake_locked() rather than wake().
  void with_kernel_lock(const std::function<void()>& fn);

  // Voluntarily gives up the remainder of this time slice (svcSleepThread(0)),
  // letting an equal- or higher-priority runnable thread run.
  void yield();

  // Time-slice rotation point: preempts the current guest thread after its
  // 2 ms quantum has elapsed and hands the CPU to the next runnable thread.
  void safe_point();

  // Terminates the calling KThread and switches away from it.
  void exit_current();

  // Creates a new KThread with priority `prio` pinned to logical processor
  // `processor`, which will run `body`. Returns the (not yet started) thread.
  KThread* spawn(int32_t prio, int processor, std::function<void(KThread*)> body);
};

}  // namespace kern
}  // namespace fab

// CPU context of the host thread currently executing guest code.
extern "C" CPUContext* fab_current_ctx();

#endif  // FABSTYLE_RUNTIME_KERNEL_SCHEDULER_HPP
