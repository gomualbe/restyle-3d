#ifndef FABSTYLE_HLE_FRAME_COUNTER_HPP
#define FABSTYLE_HLE_FRAME_COUNTER_HPP

#include <cstdint>

namespace fab::hle {

class FrameCounter {
public:
    explicit FrameCounter(uint32_t target);

    bool on_gsp_wait_wake(uint32_t thread_id, uint32_t pc);
    void on_unimpl();
    void reset();

    uint32_t count() const;
    uint32_t thread_id() const;
    uint32_t last_pc() const;
    uint32_t target() const;

private:
    uint32_t target_ = 0;
    uint32_t count_ = 0;
    uint32_t thread_ = 0;
    uint32_t pc_ = 0;
};

} // namespace fab::hle

#endif // FABSTYLE_HLE_FRAME_COUNTER_HPP
