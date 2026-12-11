// src/game/frame_loop.hpp -- frame loop (vblank wait) detection for fab.
#ifndef FABSTYLE_GAME_FRAME_LOOP_HPP
#define FABSTYLE_GAME_FRAME_LOOP_HPP

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>

namespace fab {

// Detects a frame loop: consecutive waits on a GSP interrupt event by the same
// guest thread. Waits on other handles are ignored; a GSP wait by another thread
// restarts the count at 1. The first time `frames` is reached a single
// "M2: frame loop reached" stop is reported.
class FrameLoop {
public:
    // True when the handle is a GSP interrupt event.
    using IsGspEvent = std::function<bool(uint32_t handle)>;

    FrameLoop(uint32_t frames, IsGspEvent is_gsp_event);

    // Process wait hook (see install_frame_loop). Counts only when handles[index] is a GSP event.
    void on_wait_wake(uint32_t thread_id, uint32_t pc, const uint32_t* handles, int32_t count, int32_t index);

    // Called when an UNIMPL line is logged; resets the consecutive count.
    void on_unimpl();

    bool reached() const;
    uint32_t count() const;

private:
    uint32_t target_;
    IsGspEvent is_gsp_event_;
    uint32_t count_ = 0;
    uint32_t thread_ = 0;
    bool reached_ = false;
    mutable std::mutex mu_;
};

// Installs `loop` as the process wait hook. Passing nullptr removes it.
void install_frame_loop(FrameLoop* loop);

// VBlank source at 59.83 Hz on the calling host thread: runs gsp_vblank() and hid_update()
// each period until `quit` is set. No guest thread is involved.
void vblank_loop(const std::atomic<bool>& quit);

}  // namespace fab

#endif  // FABSTYLE_GAME_FRAME_LOOP_HPP
