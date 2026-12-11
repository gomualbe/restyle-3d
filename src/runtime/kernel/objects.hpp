#ifndef FABSTYLE_RUNTIME_KERNEL_OBJECTS_HPP
#define FABSTYLE_RUNTIME_KERNEL_OBJECTS_HPP

#include <cstdint>
#include <memory>
#include <vector>

#include "runtime/kernel/kthread.hpp"

namespace fab::kern {

enum class ResetType : uint8_t { OneShot = 0, Sticky = 1, Pulse = 2 };

constexpr uint32_t kErrNotOwner = 0xD8E0041Fu;
constexpr uint32_t kErrTimeout = 0x09401BFEu;
constexpr uint32_t kErrInvalidHandle = 0xD8E007F7u;
constexpr uint32_t kWakeTimeout = 0x80000000u;    // wake reason when a wait timed out (signalled waits use the index 0..n-1 as reason)
constexpr uint32_t kWakeSignalledAll = 0x40000000u; // wake reason for a satisfied wait_all

struct KAddressArbiter;
class KObject;
void notify_locked(KObject* obj);

struct WaitRecord {
    KThread* thread = nullptr;
    uint64_t gen = 0;
    uint64_t seq = 0;
    int32_t priority = 0;
    std::vector<class KObject*> objs;
    bool wait_all = false;
    bool done = false;
    uint32_t result = 0;
    int32_t index = -1;
    KAddressArbiter* arb = nullptr;
    uint32_t addr = 0;
};

class KObject {
public:
    virtual ~KObject() = default;
    virtual bool should_wait(KThread* t) const = 0;
    virtual void acquire(KThread* t) = 0;
    std::vector<WaitRecord*> waiters;
};

class KEvent : public KObject {
public:
    explicit KEvent(ResetType reset);
    ~KEvent() override = default;
    bool should_wait(KThread* t) const override;
    void acquire(KThread* t) override;
    void set();
    void clear();
    bool signaled() const;
    ResetType reset_type() const;

private:
    ResetType reset_;
    bool signaled_ = false;
};

class KMutex : public KObject {
public:
    KMutex();
    ~KMutex() override = default;
    bool should_wait(KThread* t) const override;
    void acquire(KThread* t) override;
    uint32_t release(KThread* t);

private:
    KThread* owner_ = nullptr;
    uint32_t count_ = 0;
};

// 3dbrew result codes: InvalidEnumValue (1005) and OutOfRange (1021).
constexpr uint32_t kErrInvalidEnum = 0xD8E007EDu;
constexpr uint32_t kErrOutOfRange = 0xD8E007FDu;

class KSemaphore : public KObject {
public:
    KSemaphore(int32_t init, int32_t max);
    ~KSemaphore() override = default;
    bool should_wait(KThread* t) const override;
    void acquire(KThread* t) override;
    uint32_t release(int32_t count, int32_t* prev_count);

private:
    int32_t count_;
    int32_t max_;
};

class KTimer : public KObject {
public:
    explicit KTimer(ResetType reset);
    ~KTimer() override = default;
    bool should_wait(KThread* t) const override;
    void acquire(KThread* t) override;
    bool signaled() const;
    ResetType reset_type() const;
    void cancel();
    void fire_locked();

private:
    ResetType reset_;
    bool signaled_ = false;
};

class KAddressArbiter : public KObject {
public:
    KAddressArbiter();
    ~KAddressArbiter() override = default;
    bool should_wait(KThread* t) const override;
    void acquire(KThread* t) override;

    std::vector<WaitRecord*> arb_waiters;
};

class KSharedMemory : public KObject {
public:
    KSharedMemory(uint32_t addr, uint32_t size, uint32_t owner_perms, uint32_t other_perms);
    ~KSharedMemory() override = default;
    bool should_wait(KThread* t) const override;
    void acquire(KThread* t) override;

    constexpr uint32_t addr() const { return addr_; }
    constexpr uint32_t size() const { return size_; }
    constexpr uint32_t owner_perms() const { return owner_perms_; }
    constexpr uint32_t other_perms() const { return other_perms_; }
    // Guest address the block is mapped at; 0 while unmapped (creator address 0).
    uint32_t guest_addr() const { return guest_addr_; }
    void set_guest_addr(uint32_t a) { guest_addr_ = a; }

private:
    uint32_t addr_;
    uint32_t size_;
    uint32_t owner_perms_;
    uint32_t other_perms_;
    uint32_t guest_addr_ = 0;
};

class KThreadObject : public KObject {
public:
    explicit KThreadObject(KThread* t);
    ~KThreadObject() override = default;
    bool should_wait(KThread* t) const override;
    void acquire(KThread* t) override;
    constexpr KThread* thread() const { return thread_; }
    void mark_exited_locked();

private:
    KThread* thread_;
    bool exited_ = false;
};

}  // namespace fab::kern

#endif  // FABSTYLE_RUNTIME_KERNEL_OBJECTS_HPP
