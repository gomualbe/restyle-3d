#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "fabstyle/mem.h"
#include "hle/hid.hpp"
#include "hle/ipc.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/objects.hpp"
#include "runtime/kernel/handles.hpp"

namespace fab::hle {

namespace {

constexpr uint32_t kHidShmSize = 0x1000u;

// Shared-memory layout offsets.
constexpr uint32_t kPadIndexOff = 0x000u;   // u32 ring index
constexpr uint32_t kPadRingOff = 0x008u;    // first ring entry
constexpr uint32_t kPadEntrySize = 0x14u;   // entry: u32 tick_lo, u32 tick_hi, u32 current buttons,
                                            //        u32 pressed buttons, s16 circle_x, s16 circle_y
constexpr uint32_t kPadRingCount = 8u;
constexpr uint32_t kTouchOff = 0x0C0u;      // touch section, written as zeros
constexpr uint32_t kTouchSize = 0x0A0u;

struct HidState {
    std::mutex mu;
    std::function<PadSnapshot()> source;
    std::shared_ptr<fab::kern::KSharedMemory> shm;
    std::shared_ptr<fab::kern::KEvent> pad0, pad1, accel, gyro, debug_pad;
    uint32_t index = 0;
    uint32_t prev_buttons = 0;
    uint64_t last_tick = 0;
};

HidState& hid_state() {
    static HidState s;
    return s;
}

void write_pad_entry(uint32_t addr, uint64_t tick, uint32_t current, uint32_t pressed, int16_t circle_x, int16_t circle_y) {
    MEM_WRITE32(addr + 0, (uint32_t)(tick & 0xFFFFFFFFu));
    MEM_WRITE32((uint32_t)(addr + 4), (uint32_t)(tick >> 32));
    MEM_WRITE32((uint32_t)(addr + 8), current);
    MEM_WRITE32((uint32_t)(addr + 12), pressed);
    MEM_WRITE16((uint32_t)(addr + 16), (uint16_t)circle_x);
    MEM_WRITE16((uint32_t)(addr + 18), (uint16_t)circle_y);
}

void write_touch_zero(uint32_t guest_base) {
    const uint32_t addr = (uint32_t)(guest_base + kTouchOff);
    for (uint32_t off = 0; off < kTouchSize; off += 4u) {
        MEM_WRITE32((uint32_t)(addr + off), 0u);
    }
}

} // namespace

void hid_update(uint64_t tick) {
    fab::hle::HidState& s = fab::hle::hid_state();

    std::unique_lock<std::mutex> lk(s.mu);
    if (!s.shm) return;

    PadSnapshot snap = s.source ? s.source() : PadSnapshot{};

    s.index = (s.index + 1u) % kPadRingCount;
    s.prev_buttons = snap.buttons;
    s.last_tick = tick;

    const uint32_t guest = s.shm->guest_addr();
    if (guest != 0u) {
        write_pad_entry((uint32_t)(guest + kPadRingOff + s.index * kPadEntrySize),
                        tick, snap.buttons, snap.buttons,
                        snap.circle_x, snap.circle_y);
        MEM_WRITE32((uint32_t)(guest + kPadIndexOff), (uint32_t)s.index);
        write_touch_zero(guest);
    }

    const auto pad0 = s.pad0;
    lk.unlock();

    if (pad0) fab::kern::signal_and_yield([pad0]() { pad0->set(); });
}

namespace {

void get_ipc_handles(fab::hle::IpcResponse& resp) {
    fab::hle::HidState& s = hid_state();
    std::lock_guard<std::mutex> lk(s.mu);

    if (!s.shm) {
        s.shm = fab::kern::create_shared_memory(kHidShmSize, 0x3u, 0x1u);
        s.pad0      = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
        s.pad1      = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
        s.accel     = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
        s.gyro      = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
        s.debug_pad = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
    }

    uint32_t h[6];
    h[0] = fab::kern::process_handle_table().add(s.shm);
    h[1] = fab::kern::process_handle_table().add(s.pad0);
    h[2] = fab::kern::process_handle_table().add(s.pad1);
    h[3] = fab::kern::process_handle_table().add(s.accel);
    h[4] = fab::kern::process_handle_table().add(s.gyro);
    h[5] = fab::kern::process_handle_table().add(s.debug_pad);

    resp.set_result(0u);
    for (int i = 0; i < 6; ++i) {
        resp.add_copy_handle(h[i]);
    }
}

} // namespace

namespace {

class HidService : public Service {
public:
    explicit HidService(std::string name) : Service(std::move(name)) {}

    bool has_command(uint32_t cmd_id) const override {
        switch (cmd_id) {
            case 0x000Au:
            case 0x0011u:
            case 0x0012u:
            case 0x0013u:
            case 0x0014u:
            case 0x0015u:
            case 0x0016u:
            case 0x0017u:
                return true;
            default:
                return false;
        }
    }

    void handle(const IpcRequest& req, IpcResponse& resp) override;
};

void HidService::handle(const IpcRequest& req, IpcResponse& resp) {
    switch (req.cmd_id) {
        case 0x000Au:
            get_ipc_handles(resp);
            break;
        case 0x0011u:
        case 0x0012u:
        case 0x0013u:
        case 0x0014u:
        case 0x0016u:
            resp.set_result(0u);
            break;
        case 0x0015u:
            resp.set_result(0u);
            resp.add_value(0x3F800000u);
            break;
        case 0x0017u:
            resp.set_result(0u);
            resp.add_value(0x3Fu);
            break;
        default:
            resp.set_result(0u);
            break;
    }
}

} // namespace

void set_pad_source(std::function<PadSnapshot()> fn) {
    std::lock_guard<std::mutex> lk(hid_state().mu);
    HidState& s = hid_state();
    s.source = std::move(fn);
}

void hid_reset_for_tests()
{
    HidState& s = hid_state();
    std::lock_guard<std::mutex> lock(s.mu);
    s.source = nullptr;
    s.shm.reset();
    s.pad0.reset();
    s.pad1.reset();
    s.accel.reset();
    s.gyro.reset();
    s.debug_pad.reset();
    s.index = 0;
    s.prev_buttons = 0;
    s.last_tick = 0;
}

void install_hid_service()
{
    fab::hle::register_service(std::make_shared<HidService>("hid:USER"));
    fab::hle::register_service(std::make_shared<HidService>("hid:SPVR"));
}

} // namespace fab::hle
