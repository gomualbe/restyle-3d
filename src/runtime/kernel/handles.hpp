#ifndef FABSTYLE_RUNTIME_KERNEL_HANDLES_HPP
#define FABSTYLE_RUNTIME_KERNEL_HANDLES_HPP

#include <cstdint>
#include <functional>
#include <map>
#include <memory>

#include "runtime/kernel/objects.hpp"

namespace fab::kern {

constexpr uint32_t kPseudoCurrentThread = 0xFFFF8000u;
constexpr uint32_t kPseudoCurrentProcess = 0xFFFF8001u;

constexpr uint32_t kArbSignal = 0;
constexpr uint32_t kArbWaitIfLessThan = 1;
constexpr uint32_t kArbDecrementAndWaitIfLessThan = 2;
constexpr uint32_t kArbWaitIfLessThanTimeout = 3;
constexpr uint32_t kArbDecrementAndWaitIfLessThanTimeout = 4;

// Returned by arbitrate() when `type` is not one of the kArb* values above.
constexpr uint32_t kErrInvalidEnum = 0xD8E007F2u;

class HandleTable {
public:
    // Returns a new nonzero handle owning `obj`.
    uint32_t add(std::shared_ptr<KObject> obj);
    // nullptr if unknown; pseudo handles resolve as documented elsewhere.
    std::shared_ptr<KObject> get(uint32_t handle) const;
    // false if unknown.
    bool close(uint32_t handle);
    void clear();

private:
    std::map<uint32_t, std::shared_ptr<KObject>> objects_;
    uint32_t next_ = 1;
};

// Process-wide handle table (takes the kernel lock internally).
HandleTable& process_handle_table();

// Clears process_handle_table and stops/joins the shared timer thread.
void reset_objects_for_tests();

// Waits on `n` handles; timeout_ns <0 infinite, 0 poll, >0 relative ns.
uint32_t wait_sync_n(const uint32_t* handles, int32_t n, bool wait_all,
                     int64_t timeout_ns, int32_t* out_index);

// Performs one atomic arbitration on `arb` at address `addr`.
uint32_t arbitrate(KAddressArbiter& arb, uint32_t addr, uint32_t type,
                   int32_t value, int64_t timeout_ns);

// Arms `timer` via the shared timer thread (takes the kernel lock).
void timer_arm(KTimer& timer, int64_t initial_ns, int64_t period_ns);

// Runs `fn` under the kernel lock (signal operations), then yields if a thread of higher priority than the caller was woken.
void signal_and_yield(const std::function<void()>& fn);

// Disarms `timer`; caller must already hold the kernel lock.
void timer_cancel_locked(KTimer& timer);

}  // namespace fab::kern

#endif  // FABSTYLE_RUNTIME_KERNEL_HANDLES_HPP
