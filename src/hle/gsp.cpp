#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include "fabstyle/mem.h"
#include "hle/gsp.hpp"
#include "hle/ipc.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/objects.hpp"
#include "runtime/kernel/scheduler.hpp"

namespace fab::hle {
namespace {

constexpr uint32_t kGspShmSize = 0x1000u;
constexpr uint32_t kFirstInitResult = 0x2A07519Eu;
constexpr uint32_t kIrqStride = 0x40u;
constexpr uint32_t kIrqIdsOffset = 0x0Cu;
constexpr uint32_t kIrqIdsMax = 0x34u;
constexpr uint32_t kGxBase = 0x800u;
constexpr uint32_t kGxStride = 0x200u;
constexpr uint32_t kGxCmdOffset = 0x10u;
constexpr uint32_t kGxCmdSize = 0x20u;
constexpr uint32_t kMaxClients = 4u;

constexpr uint8_t kIrqPsc0 = 0u;
constexpr uint8_t kIrqPsc1 = 1u;
constexpr uint8_t kIrqVBlank0 = 2u;
constexpr uint8_t kIrqVBlank1 = 3u;
constexpr uint8_t kIrqPpf = 4u;
constexpr uint8_t kIrqP3d = 5u;
constexpr uint8_t kIrqDma = 6u;

struct GspClient {
    std::shared_ptr<fab::kern::KEvent> event;
};

struct GspState {
    std::mutex mu;
    std::shared_ptr<fab::kern::KSharedMemory> shm;
    std::vector<GspClient> clients;
    std::map<uint32_t, uint32_t> hw_regs;
    bool first_registered = false;
};

GspState& gsp_state() {
    static GspState state{};
    return state;
}

}  // namespace

namespace {

void push_interrupt(uint32_t irq_addr, uint8_t id) {
    const uint32_t head = MEM_READ8(irq_addr + 0);
    const uint32_t count = MEM_READ8(irq_addr + 1);

    if (count < kIrqIdsMax) {
        const uint32_t pos = (head + count) % kIrqIdsMax;
        MEM_WRITE8(irq_addr + kIrqIdsOffset + pos, static_cast<uint8_t>(id));
        MEM_WRITE8(irq_addr + 1, static_cast<uint8_t>(count + 1));
    } else {
        MEM_WRITE8(irq_addr + 2, static_cast<uint8_t>(1));
    }
}

void fill_memory(uint32_t start, uint32_t end, uint32_t value) {
  const uint64_t begin = (static_cast<uint64_t>(start) + 3u) & ~uint64_t{3};
  const uint64_t limit = static_cast<uint64_t>(end);

  for (uint64_t addr = begin; addr + 4 <= limit; addr += 4) {
    MEM_WRITE32(static_cast<uint32_t>(addr), value);
  }
}

void run_gx_queue(uint32_t gx_addr, uint32_t irq_addr) {
    const uint32_t index = MEM_READ8(gx_addr);
    const uint32_t count = MEM_READ8(gx_addr + 1);

    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t slot = (index + i) % 15u;
        const uint32_t cmd = gx_addr + 0x20u + 0x20u * slot;

        const uint32_t id = MEM_READ32(cmd) & 0xFFu;

        switch (id) {
            case 2: { // MemoryFill
                const uint32_t b0_start = MEM_READ32(cmd + 0x4);
                const uint32_t b0_value = MEM_READ32(cmd + 0x8);
                const uint32_t b0_end   = MEM_READ32(cmd + 0xC);
                if (b0_start != b0_end) {
                    fill_memory(b0_start, b0_end, b0_value);
                    push_interrupt(irq_addr, kIrqPsc0);
                }

                const uint32_t b1_start = MEM_READ32(cmd + 0x10);
                const uint32_t b1_value = MEM_READ32(cmd + 0x14);
                const uint32_t b1_end   = MEM_READ32(cmd + 0x18);
                if (b1_start != b1_end) {
                    fill_memory(b1_start, b1_end, b1_value);
                    push_interrupt(irq_addr, kIrqPsc1);
                }
                break;
            }
            case 0: // DMA
                push_interrupt(irq_addr, kIrqDma);
                break;
            case 1: // P3D
                push_interrupt(irq_addr, kIrqP3d);
                break;
            case 3: // PP2D
            case 4: // PPF
                push_interrupt(irq_addr, kIrqPpf);
                break;
            default: // 5 and unknown ids do nothing
                break;
        }
    }

    MEM_WRITE8(gx_addr, static_cast<uint8_t>((index + count) % 15u));
    MEM_WRITE8(gx_addr + 1, static_cast<uint8_t>(0));
}

}  // namespace

namespace {

void register_interrupt_relay_queue(const IpcRequest& req, IpcResponse& resp) {
    std::lock_guard<std::mutex> lk(gsp_state().mu);
    GspState& st = gsp_state();

    if (!st.shm) {
        st.shm = fab::kern::create_shared_memory(kGspShmSize, 0x3u, 0x1u);
    }

    if (st.clients.size() >= kMaxClients) {
        resp.set_result(0xD900182Fu);
        return;
    }

    std::shared_ptr<fab::kern::KEvent> event;
    if (!req.handles.empty()) {
        event = std::dynamic_pointer_cast<fab::kern::KEvent>(
            fab::kern::process_handle_table().get(req.handles[0]));
    }

    if (!event) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    const uint32_t index = static_cast<uint32_t>(st.clients.size());
    st.clients.push_back(GspClient{event});

    const uint32_t h = fab::kern::process_handle_table().add(st.shm);

    resp.set_result(st.first_registered ? 0u : kFirstInitResult);
    st.first_registered = true;

    resp.add_value(index);
    resp.add_copy_handle(h);
}

void trigger_cmd_req_queue(IpcResponse& resp) {
  std::lock_guard<std::mutex> lk(gsp_state().mu);
  GspState& st = gsp_state();
  if (st.shm && st.shm->guest_addr() != 0u) {
    const uint32_t guest = st.shm->guest_addr();
    for (uint32_t i = 0; i < st.clients.size(); ++i) {
      run_gx_queue(guest + kGxBase + i * kGxStride, guest + i * kIrqStride);
    }
  }
  resp.set_result(0u);
}

void write_hw_regs(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 2 || req.buffers.empty()) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t reg = req.normal[0];
    const uint32_t size = req.normal[1];
    const uint32_t data = req.buffers[0].addr;

    if (size > req.buffers[0].size || (size % 4) != 0) {
        resp.set_result(0xD900182Fu);
        return;
    }

    GspState& st = gsp_state();
    std::lock_guard<std::mutex> lock(st.mu);
    for (uint32_t off = 0; off < size; off += 4) {
        st.hw_regs[reg + off] = MEM_READ32(data + off);
    }

    resp.set_result(0u);
}

void write_hw_regs_with_mask(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 2 || req.buffers.size() < 2) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t reg = req.normal[0];
    const uint32_t size = req.normal[1];
    const uint32_t data = req.buffers[0].addr;
    const uint32_t mask = req.buffers[1].addr;

    if (size > req.buffers[0].size || size > req.buffers[1].size || size % 4 != 0) {
        resp.set_result(0xD900182Fu);
        return;
    }

    GspState& st = gsp_state();
    std::lock_guard<std::mutex> lock(st.mu);

    for (uint32_t off = 0; off < size; off += 4) {
        const uint32_t m = MEM_READ32(mask + off);
        const uint32_t d = MEM_READ32(data + off);
        uint32_t& slot = st.hw_regs[reg + off];
        slot = (slot & ~m) | (d & m);
    }

    resp.set_result(0u);
}

void read_hw_regs(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 2) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t reg = req.normal[0];
    const uint32_t size = req.normal[1];

    uint32_t out = 0, out_size = 0;
    if (!client_static_buffer(0, &out, &out_size) || size > out_size || (size % 4) != 0) {
        resp.set_result(0xD900182Fu);
        return;
    }

    GspState& state = gsp_state();
    std::lock_guard<std::mutex> lock(state.mu);

    for (uint32_t off = 0; off < size; off += 4) {
        uint32_t value = 0;
        auto it = state.hw_regs.find(reg + off);
        if (it != state.hw_regs.end()) {
            value = it->second;
        }
        MEM_WRITE32(out + off, value);
    }

    resp.add_static_buffer(0, out, size);
    resp.set_result(0u);
}

class GspGpuService : public Service {
public:
    GspGpuService() : Service("gsp::Gpu") {}

    bool has_command(uint32_t cmd_id) const override {
        switch (cmd_id) {
            case 0x0001u:
            case 0x0002u:
            case 0x0004u:
            case 0x0005u:
            case 0x0008u:
            case 0x0009u:
            case 0x000Bu:
            case 0x000Cu:
            case 0x0010u:
            case 0x0013u:
            case 0x0014u:
            case 0x0016u:
            case 0x0017u:
            case 0x001Fu:
                return true;
            default:
                return false;
        }
    }

    void handle(const IpcRequest& req, IpcResponse& resp) override {
        switch (req.cmd_id) {
            case 0x0001u:
                write_hw_regs(req, resp);
                break;
            case 0x0002u:
                write_hw_regs_with_mask(req, resp);
                break;
            case 0x0004u:
                read_hw_regs(req, resp);
                break;
            case 0x000Cu:
                trigger_cmd_req_queue(resp);
                break;
            case 0x0013u:
                register_interrupt_relay_queue(req, resp);
                break;
            case 0x0005u:
            case 0x0008u:
            case 0x0009u:
            case 0x000Bu:
            case 0x0010u:
            case 0x0014u:
            case 0x0016u:
            case 0x0017u:
            case 0x001Fu:
                resp.set_result(0u);
                break;
            default:
                resp.set_result(0xD900182Fu);
                break;
        }
    }
};

}  // namespace

void gsp_vblank() {
    std::vector<std::shared_ptr<fab::kern::KEvent>> events;
    uint32_t guest = 0u;

    {
        auto& st = gsp_state();
        std::lock_guard<std::mutex> lock(st.mu);
        if (!st.shm) return;
        guest = st.shm->guest_addr();
        if (guest == 0u) return;
        for (const auto& client : st.clients) {
            const uint32_t irq = guest + static_cast<uint32_t>(&client - st.clients.data()) * kIrqStride;
            push_interrupt(irq, kIrqVBlank0);
            push_interrupt(irq, kIrqVBlank1);
            if (client.event) events.push_back(client.event);
        }
    }

    // The host wrote guest memory that the guest reads with LDREX/STREX: invalidate every guest
    // thread's exclusive monitor so a STREX that began before this write fails (hardware semantics).
    fab::kern::Scheduler::get().clear_exclusive_monitors();

    if (events.empty()) return;

    fab::kern::Scheduler::get().with_kernel_lock([events] {
        for (auto& ev : events) {
            ev->set();
        }
    });
}

bool gsp_is_interrupt_event(uint32_t handle) {
    auto& st = gsp_state();
    std::lock_guard<std::mutex> lock(st.mu);

    auto obj = fab::kern::process_handle_table().get(handle);
    if (!obj) return false;

    for (const auto& client : st.clients) {
        if (client.event &&
            static_cast<fab::kern::KObject*>(client.event.get()) == obj.get()) {
            return true;
        }
    }
    return false;
}

void gsp_reset_for_tests() {
    auto& st = gsp_state();
    std::lock_guard<std::mutex> lock(st.mu);

    st.shm.reset();
    st.clients.clear();
    st.hw_regs.clear();
    st.first_registered = false;
}

std::shared_ptr<Service> make_gsp_gpu_service() {
    return std::make_shared<GspGpuService>();
}

void install_gsp_gpu() {
    register_service(make_gsp_gpu_service());
}

}  // namespace fab::hle
