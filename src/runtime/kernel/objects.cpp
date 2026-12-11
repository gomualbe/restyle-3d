#include "runtime/kernel/objects.hpp"
#include "runtime/kernel/scheduler.hpp"

namespace fab::kern {

KEvent::KEvent(ResetType reset) : reset_(reset), signaled_(false) {}

bool KEvent::should_wait(KThread*) const { return !signaled_; }

void KEvent::acquire(KThread*) {
    if (reset_ == ResetType::OneShot) {
        signaled_ = false;
    }
}

void KEvent::set() {
    signaled_ = true;
    notify_locked(this);
    if (reset_ == ResetType::Pulse) {
        signaled_ = false;
    }
}

void KEvent::clear() { signaled_ = false; }

bool KEvent::signaled() const { return signaled_; }

ResetType KEvent::reset_type() const { return reset_; }

KMutex::KMutex() {}

bool KMutex::should_wait(KThread* t) const {
    return owner_ != nullptr && owner_ != t;
}

void KMutex::acquire(KThread* t) {
    owner_ = t;
    ++count_;
}

uint32_t KMutex::release(KThread* t) {
    if (owner_ != t) {
        return kErrNotOwner;
    }
    if (count_ > 0) {
        --count_;
    }
    if (count_ == 0) {
        owner_ = nullptr;
        notify_locked(this);
    }
    return 0;
}

KSemaphore::KSemaphore(int32_t init, int32_t max) : count_(init), max_(max) {}

bool KSemaphore::should_wait(KThread*) const { return count_ <= 0; }

void KSemaphore::acquire(KThread*) { --count_; }

uint32_t KSemaphore::release(int32_t count, int32_t* prev_count) {
    if (count <= 0 || count_ + count > max_) return kErrSemaphoreOverflow;
    if (prev_count != nullptr) *prev_count = count_;
    count_ += count;
    notify_locked(this);
    return 0;
}

KTimer::KTimer(ResetType reset) : reset_(reset), signaled_(false) {}

bool KTimer::should_wait(KThread*) const { return !signaled_; }

void KTimer::acquire(KThread*) {
    if (reset_ == ResetType::OneShot) signaled_ = false;
}

bool KTimer::signaled() const { return signaled_; }

ResetType KTimer::reset_type() const { return reset_; }

void KTimer::cancel() { signaled_ = false; }

void KTimer::fire_locked() {
    signaled_ = true;
    notify_locked(this);
    if (reset_ == ResetType::Pulse) signaled_ = false;
}

KAddressArbiter::KAddressArbiter() {}

bool KAddressArbiter::should_wait(KThread*) const { return false; }

void KAddressArbiter::acquire(KThread*) {}

KSharedMemory::KSharedMemory(uint32_t addr, uint32_t size, uint32_t owner_perms, uint32_t other_perms) : addr_(addr), size_(size), owner_perms_(owner_perms), other_perms_(other_perms) {}

bool KSharedMemory::should_wait(KThread*) const {
    return false;
}

void KSharedMemory::acquire(KThread*) {}

KThreadObject::KThreadObject(KThread* t) : thread_(t), exited_(false) {}

bool KThreadObject::should_wait(KThread*) const {
    return !exited_;
}

void KThreadObject::acquire(KThread*) {}

void KThreadObject::mark_exited_locked() {
    exited_ = true;
    notify_locked(this);
}

} // namespace fab::kern
