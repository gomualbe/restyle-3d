#include "hle/frame_counter.hpp"

namespace fab::hle {

FrameCounter::FrameCounter(uint32_t target)
    : target_(target), count_(0), thread_(0), pc_(0) {}

bool FrameCounter::on_gsp_wait_wake(uint32_t thread_id, uint32_t pc) {
    if (count_ != 0 && thread_ != thread_id) {
        count_ = 0;
    }
    thread_ = thread_id;
    pc_ = pc;
    ++count_;
    return count_ >= target_;
}

void FrameCounter::on_unimpl() {
    count_ = 0;
}

void FrameCounter::reset() {
    count_ = 0;
    thread_ = 0;
    pc_ = 0;
}

uint32_t FrameCounter::count() const { return count_; }

uint32_t FrameCounter::thread_id() const { return thread_; }

uint32_t FrameCounter::last_pc() const { return pc_; }

uint32_t FrameCounter::target() const { return target_; }

}  // namespace fab::hle
