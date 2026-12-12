#ifndef FABSTYLE_RUNTIME_KERNEL_SCHEDULER_HPP
#define FABSTYLE_RUNTIME_KERNEL_SCHEDULER_HPP

#include <cstdint>
#include <functional>
#include <string>

#include "fabstyle/cpu_context.h"
#include "runtime/kernel/kthread.hpp"

namespace fab {
namespace kern {

// Receives scheduler event lines (the first time-slice rotation of each thread). Installed by the
// SVC layer; without it the lines are dropped.
using SchedulerLogFn = void (*)(const std::string& line);
void set_scheduler_log(SchedulerLogFn fn);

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

  // Scheduler::block_current()
  // Must be called WITHOUT the kernel lock held; it acquires the lock itself,
  // releases it while the caller sleeps, and re-acquires it before returning.
  // Record the wait inside with_kernel_lock() BEFORE calling this function: a
  // wake arriving in between is kept as a pending wake, so block_current() then
  // returns immediately instead of sleeping.
  // Returns the reason passed to the wake that resumed the caller.
  // Calling from a non-guest host thread is a bug and is asserted against.
  uint32_t block_current();

  // Wakes `t`, handing it `reason` for its next block_current() return. Takes
  // the kernel lock internally. Does NOT preempt: callers that want to give way
  // to a higher-priority woken thread must call yield() afterwards.
  void wake(KThread* t, uint32_t reason = 0);

  // Same as wake(), but assumes the caller already holds the kernel lock via
  // with_kernel_lock(). Use this from inside with_kernel_lock() callbacks to
  // avoid recursive locking.
  void wake_locked(KThread* t, uint32_t reason = 0);

  // Scheduler::with_kernel_lock(fn)
  // Runs fn with the kernel lock held; fn must not call block_current(),
  // yield(), exit_current(), or anything else that takes the kernel lock.
  // fab_guest_stop() (the guest's stop entry point) must never be called from
  // inside such a callback: it joins guest threads that need this same lock.
  // Usable from any host thread, including non-guest threads; inside fn use
  // wake_locked() rather than wake().
  void with_kernel_lock(const std::function<void()>& fn);

  // Invalidates the exclusive monitor (LDREX/STREX) of every guest thread. Call it after a host
  // thread wrote guest memory that guest code accesses with LDREX/STREX (global monitor
  // invalidation by another agent). Takes the kernel lock; do not call it from inside
  // with_kernel_lock() or while holding a service mutex.
  void clear_exclusive_monitors();

  // Test hook: true when the calling guest thread has a wake recorded that no block_current()
  // has consumed yet.
  bool has_pending_wake_for_tests();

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
