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

constexpr uint32_t kHidShmSize = 0x1000u;              // total shared-memory region size
constexpr uint32_t kPadTickOff = 0x00u;                // s64 tick of the latest update
constexpr uint32_t kPadPrevTickOff = 0x08u;            // s64 tick of the previous update
constexpr uint32_t kPadIndexOff = 0x10u;               // u32 index of the latest entry (0..7)
constexpr uint32_t kPadRawCircleOff = 0x1Cu;           // s16 circle x, s16 circle y
constexpr uint32_t kPadRingOff = 0x28u;                // first of 8 pad entries
constexpr uint32_t kPadEntrySize = 0x10u;              // u32 current, u32 pressed, u32 released, s16 cx, s16 cy
constexpr uint32_t kPadRingCount = 8u;                 // number of pad ring slots
constexpr uint32_t kTouchTickOff = 0xA8u;              // s64 touch tick
constexpr uint32_t kTouchPrevTickOff = 0xB0u;          // s64 previous touch tick
constexpr uint32_t kTouchIndexOff = 0xB8u;             // u32 touch index
constexpr uint32_t kTouchRawOff = 0xBCu;               // u16 raw x, u16 raw y
constexpr uint32_t kTouchRingOff = 0xC8u;              // first of 8 touch entries
constexpr uint32_t kTouchEntrySize = 0x08u;            // u16 x, u16 y, u32 pressed
constexpr uint32_t kTouchRingCount = 8u;               // number of touch ring slots
constexpr uint32_t kTouchSectionEnd = 0x108u;          // accelerometer section starts here

struct HidState {
    std::mutex mu;
    std::function<PadSnapshot()> source;
    std::shared_ptr<fab::kern::KSharedMemory> shm;
    std::shared_ptr<fab::kern::KEvent> pad0, pad1, accel, gyro, debug_pad;
    uint32_t index = 0;
    uint32_t prev_buttons = 0;
    uint64_t last_tick = 0;
    bool touch_zeroed = false;
};

HidState& hid_state() {
    static HidState s;
    return s;
}

void write_pad_entry(uint32_t addr, uint32_t current, uint32_t pressed, uint32_t released, int16_t circle_x, int16_t circle_y) {
    MEM_WRITE32((uint32_t)(addr + 0),  (uint32_t)current);
    MEM_WRITE32((uint32_t)(addr + 4),  (uint32_t)pressed);
    MEM_WRITE32((uint32_t)(addr + 8),  (uint32_t)released);
    MEM_WRITE16((uint32_t)(addr + 12), (uint16_t)circle_x);
    MEM_WRITE16((uint32_t)(addr + 14), (uint16_t)circle_y);
}

void write_tick(uint32_t addr, uint64_t tick) {
    MEM_WRITE32((uint32_t)(addr + 0), (uint32_t)(tick & 0xFFFFFFFFu));
    MEM_WRITE32((uint32_t)(addr + 4), (uint32_t)(tick >> 32));
}

void write_touch_zero(uint32_t guest_base)
{
    for (uint32_t off = kTouchTickOff; off < kTouchSectionEnd; off += 4u) {
        MEM_WRITE32((uint32_t)(guest_base + off), 0u);
    }
}

void write_touch_entry(uint32_t addr, uint16_t x, uint16_t y, uint32_t pressed)
{
    MEM_WRITE16((uint32_t)(addr + 0), x);
    MEM_WRITE16((uint32_t)(addr + 2), y);
    MEM_WRITE32((uint32_t)(addr + 4), pressed);
}

} // namespace

void hid_update(uint64_t tick) {
    fab::hle::HidState& s = fab::hle::hid_state();
    std::unique_lock<std::mutex> lk(s.mu);
    if (!s.shm) return;

    const fab::hle::PadSnapshot snap = s.source ? s.source() : fab::hle::PadSnapshot{};
    const uint32_t cur      = snap.buttons;
    const uint32_t pressed  = cur & ~s.prev_buttons;
    const uint32_t released = s.prev_buttons & ~cur;
    const uint32_t next     = (s.index + 1u) % fab::hle::kPadRingCount;

    const uint32_t guest = s.shm->guest_addr();
    if (guest != 0u) {
        fab::hle::write_pad_entry((uint32_t)(guest + fab::hle::kPadRingOff + next * fab::hle::kPadEntrySize), cur, pressed, released, snap.circle_x, snap.circle_y);
        fab::hle::write_tick((uint32_t)(guest + fab::hle::kPadPrevTickOff), s.last_tick);
        fab::hle::write_tick((uint32_t)(guest + fab::hle::kPadTickOff), tick);
        MEM_WRITE16((uint32_t)(guest + fab::hle::kPadRawCircleOff), (uint16_t)snap.circle_x);
        MEM_WRITE16((uint32_t)(guest + fab::hle::kPadRawCircleOff + 2u), (uint16_t)snap.circle_y);
        if (!s.touch_zeroed) { fab::hle::write_touch_zero(guest); s.touch_zeroed = true; }
        fab::hle::write_tick((uint32_t)(guest + fab::hle::kTouchPrevTickOff), s.last_tick);
        fab::hle::write_tick((uint32_t)(guest + fab::hle::kTouchTickOff), tick);
        const uint16_t tx = snap.touching ? snap.touch_x : 0;
        const uint16_t ty = snap.touching ? snap.touch_y : 0;
        MEM_WRITE16((uint32_t)(guest + fab::hle::kTouchRawOff), tx);
        MEM_WRITE16((uint32_t)(guest + fab::hle::kTouchRawOff + 2u), ty);
        fab::hle::write_touch_entry((uint32_t)(guest + fab::hle::kTouchRingOff + next * fab::hle::kTouchEntrySize), tx, ty, snap.touching ? 1u : 0u);
        MEM_WRITE32((uint32_t)(guest + fab::hle::kTouchIndexOff), next);
        MEM_WRITE32((uint32_t)(guest + fab::hle::kPadIndexOff), next);
    }

    s.index        = next;
    s.prev_buttons = cur;
    s.last_tick    = tick;

    const auto pad0 = s.pad0;
    lk.unlock();
    if (pad0) {
        fab::kern::signal_and_yield([pad0]() { pad0->set(); });
    }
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
    s.touch_zeroed = false;
}

void install_hid_service()
{
    fab::hle::register_service(std::make_shared<HidService>("hid:USER"));
    fab::hle::register_service(std::make_shared<HidService>("hid:SPVR"));
}

} // namespace fab::hle
