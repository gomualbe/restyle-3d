#ifndef FABSTYLE_RUNTIME_KERNEL_HANDLES_HPP
#define FABSTYLE_RUNTIME_KERNEL_HANDLES_HPP

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

#include "runtime/kernel/objects.hpp"

namespace fab::kern {

constexpr uint32_t kPseudoCurrentThread = 0xFFFF8000u;
constexpr uint32_t kPseudoCurrentProcess = 0xFFFF8001u;

constexpr uint32_t kArbSignal = 0;
constexpr uint32_t kArbWaitIfLessThan = 1;
constexpr uint32_t kArbDecrementAndWaitIfLessThan = 2;
constexpr uint32_t kArbWaitIfLessThanTimeout = 3;
constexpr uint32_t kArbDecrementAndWaitIfLessThanTimeout = 4;


// Handle table. It has its own leaf lock (mu_): it may be used with or without
// the kernel lock, but it must never take the kernel lock or the timer lock while
// holding mu_. Allowed lock order: kernel lock -> mu_.
class HandleTable {
public:
    uint32_t add(std::shared_ptr<KObject> obj);
    std::shared_ptr<KObject> get(uint32_t handle) const;
    bool close(uint32_t handle);
    void clear();
private:
    mutable std::mutex mu_;
    std::map<uint32_t, std::shared_ptr<KObject>> objects_;
    uint32_t next_ = 1;
};

// Process-wide handle table. Uses its own leaf lock (mu_), not the kernel lock.
HandleTable& process_handle_table();

// Shared waitable object of a guest thread: created on first use and kept for the thread lifetime.
std::shared_ptr<KThreadObject> thread_object_for(KThread* t);

// Forgets all thread objects (test isolation).
void clear_thread_objects();

// Clears process_handle_table and stops/joins the shared timer thread.
void reset_objects_for_tests();

// Waits on `n` handles; timeout_ns <0 infinite, 0 poll, >0 relative ns.
uint32_t wait_sync_n(const uint32_t* handles, int32_t n, bool wait_all,
                     int64_t timeout_ns, int32_t* out_index);

// Performs one atomic arbitration on `arb` at address `addr`.
uint32_t arbitrate(KAddressArbiter& arb, uint32_t addr, uint32_t type,
                   int32_t value, int64_t timeout_ns);

// Arms `timer` via the shared timer thread. Takes the kernel lock internally; must not be called with it held.
void timer_arm(std::shared_ptr<KTimer> timer, int64_t initial_ns, int64_t period_ns);

// Runs `fn` under the kernel lock (signal operations), then yields if a thread of higher priority than the caller was woken.
void signal_and_yield(const std::function<void()>& fn);

// Disarms `timer`; caller must already hold the kernel lock.
void timer_cancel_locked(KTimer& timer);

/// Creates a shared-memory block with no guest creator mapping (creator address 0).
/// HLE services create blocks with no guest address; MapMemoryBlock later maps them.
/// Returns nullptr if size is zero or not page-aligned.
inline std::shared_ptr<KSharedMemory> create_shared_memory(uint32_t size, uint32_t owner_perms, uint32_t other_perms) {
    if (size == 0u || (size & 0xFFFu) != 0u) return nullptr;
    return std::make_shared<KSharedMemory>(0u, size, owner_perms, other_perms);
}

}  // namespace fab::kern

#endif  // FABSTYLE_RUNTIME_KERNEL_HANDLES_HPP
