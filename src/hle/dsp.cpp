#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "fabstyle/mem.h"
#include "hle/dsp.hpp"
#include "hle/ipc.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/objects.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/memory.hpp"

namespace fab::hle {
namespace {

constexpr uint32_t kDspStructCount = 15u;
constexpr uint32_t kDspRegion0Base = 0x8000u;
constexpr uint32_t kDspStructSizesWords[kDspStructCount] = {
    2u,   0x900u, 0x90u,  0x180u, 0x60u,  0x10u,  0x140u, 0x5A0u,
    0x40u, 0x98u, 0x20u,  0x20u,  0x20u,  0x20u,  0x20u};
constexpr uint32_t kAudioPipe = 2u;
constexpr uint32_t kAudioInterrupt = 2u;

struct DspState {
    std::mutex mu;
    std::map<std::pair<uint32_t, uint32_t>, std::shared_ptr<fab::kern::KEvent>> events; /* key = (interrupt, channel) */
    std::map<uint32_t, std::deque<uint8_t>> pipes; /* by channel */
    std::thread ticker;
    std::atomic<bool> ticking{false};
    std::atomic<uint32_t> ticks{0};

    ~DspState();
};

DspState& dsp_state(); // function-local static, defined after the struct

} // anonymous namespace

std::vector<uint32_t> dsp_struct_sizes_words() {
  return std::vector<uint32_t>(kDspStructSizesWords,
                               kDspStructSizesWords + kDspStructCount);
}

std::vector<uint8_t> dsp_init_reply_bytes() {
  auto put_u16 = [](std::vector<uint8_t>& out, uint32_t value) {
    const auto v = static_cast<uint16_t>(value & 0xFFFFu);
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
  };

  std::vector<uint8_t> out;
  out.reserve(2u + kDspStructCount * 2u);
  put_u16(out, kDspStructCount);

  uint32_t address = kDspRegion0Base;
  for (uint32_t i = 0u; i < kDspStructCount; ++i) {
    put_u16(out, address);
    address += kDspStructSizesWords[i];
  }

  return out;
}

namespace {

void stop_ticker(DspState& s) {
  s.ticking.store(false);
  if (s.ticker.joinable()) {
    // Join without holding s.mu: the ticker thread locks s.mu while it runs,
    // so joining under the lock would deadlock.
    s.ticker.join();
  }
}

DspState::~DspState() { stop_ticker(*this); }

DspState& dsp_state() {
  static DspState state;
  return state;
}

}  // namespace

uint32_t dsp_audio_tick_count() { return dsp_state().ticks.load(); }

void dsp_stop_audio_ticker() { stop_ticker(dsp_state()); }

void dsp_reset_for_tests() {
  DspState& s = dsp_state();
  stop_ticker(s);
  {
    std::lock_guard<std::mutex> lk(s.mu);
    s.events.clear();
    for (auto& [id, pipe] : s.pipes) {
      pipe.clear();
    }
    s.ticks.store(0);
  }
}

namespace {

void register_interrupt_event(uint32_t interrupt, uint32_t channel, uint32_t handle) {
    std::shared_ptr<fab::kern::KObject> obj = fab::kern::process_handle_table().get(handle);
    auto ev = std::dynamic_pointer_cast<fab::kern::KEvent>(obj);

    DspState& s = dsp_state();
    std::lock_guard<std::mutex> lk(s.mu);
    const std::pair<uint32_t, uint32_t> key{interrupt, channel};
    if (!ev) {
        s.events.erase(key);
    } else {
        s.events[key] = ev;
    }
}

std::shared_ptr<fab::kern::KEvent> find_interrupt_event(uint32_t interrupt, uint32_t channel) {
    DspState& s = dsp_state();
    std::lock_guard<std::mutex> lk(s.mu);
    auto it = s.events.find({interrupt, channel});
    if (it == s.events.end()) {
        return nullptr;
    }
    return it->second;
}

void signal_audio_event_from_guest() {
    auto ev = find_interrupt_event(kAudioInterrupt, kAudioPipe);
    if (!ev) {
        return;
    }
    fab::kern::signal_and_yield([ev] { ev->set(); });
}

void ticker_main() {
    // 160 samples at 32728 Hz.
    constexpr std::chrono::nanoseconds period(4889000);
    auto next = std::chrono::steady_clock::now();

    while (dsp_state().ticking.load()) {
        next += period;
        std::this_thread::sleep_until(next);
        if (!dsp_state().ticking.load()) {
            break;
        }

        auto ev = find_interrupt_event(kAudioInterrupt, kAudioPipe);
        if (ev) {
            fab::kern::Scheduler::get().with_kernel_lock([ev] { ev->set(); });
        }

        // A tick is counted even when no event is registered.
        dsp_state().ticks.fetch_add(1);
    }
}

void start_ticker_once() {
    DspState& s = dsp_state();
    if (s.ticker.joinable()) {
        return;
    }
    s.ticking.store(true);
    s.ticker = std::thread(ticker_main);
}

} // namespace

namespace {

// Writes `size` bytes of guest memory into the DSP pipe identified by `channel`.
void pipe_write(uint32_t channel, uint32_t guest_addr, uint32_t size) {
    // Copy everything out of guest memory first; no lock is held here.
    std::vector<uint8_t> data;
    if (size > 0) {
        data.reserve(size);
        for (uint32_t i = 0; i < size; ++i) {
            data.push_back(MEM_READ8(guest_addr + i));
        }
    }

    // Any other channel is accepted but discarded.
    if (channel != kAudioPipe) {
        return;
    }

    bool start_ticker = false;
    bool signal_event = false;

    if (size >= 2) {
        const uint32_t command = static_cast<uint32_t>(data[0]) |
                                 (static_cast<uint32_t>(data[1]) << 8);

        // Command 0: initialize the audio pipe -> queue the init reply.
        if (command == 0) {
            std::vector<uint8_t> reply = dsp_init_reply_bytes();
            {
                std::lock_guard<std::mutex> lock(dsp_state().mu);
                auto& pipe = dsp_state().pipes[kAudioPipe];
                pipe.insert(pipe.end(), reply.begin(), reply.end());
            }
            start_ticker = true;
        }

        // Commands 1..3 queue nothing, but still wake the guest.
        signal_event = true;
    }

    if (start_ticker) {
        start_ticker_once();
    }
    if (signal_event) {
        signal_audio_event_from_guest();
    }
}

// Number of bytes currently queued for `channel` (never creates an entry).
uint32_t pipe_readable_size(uint32_t channel) {
    std::lock_guard<std::mutex> lock(dsp_state().mu);
    const auto it = dsp_state().pipes.find(channel);
    if (it == dsp_state().pipes.end()) {
        return 0u;
    }
    return static_cast<uint32_t>(it->second.size());
}

// Pops up to `max_size` queued bytes for `channel` into guest memory.
uint32_t pipe_read(uint32_t channel, uint32_t max_size, uint32_t out_addr) {
    std::vector<uint8_t> data;
    {
        std::lock_guard<std::mutex> lock(dsp_state().mu);
        const auto it = dsp_state().pipes.find(channel);
        if (it == dsp_state().pipes.end()) {
            return 0u;
        }
        std::deque<uint8_t>& pipe = it->second;
        const size_t count = static_cast<size_t>(max_size) < pipe.size()
                                 ? static_cast<size_t>(max_size)
                                 : pipe.size();
        data.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            data.push_back(pipe.front());
            pipe.pop_front();
        }
    }

    for (size_t i = 0; i < data.size(); ++i) {
        MEM_WRITE8(out_addr + static_cast<uint32_t>(i), data[i]);
    }

    return static_cast<uint32_t>(data.size());
}

} // namespace

namespace {

void cmd_register_interrupt_events(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 2u) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t handle = req.handles.empty() ? 0u : req.handles[0];
    register_interrupt_event(req.normal[0], req.normal[1], handle);
    resp.set_result(0u);
}

void cmd_write_process_pipe(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 2u || req.buffers.empty()) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t channel = req.normal[0];
    const IpcRequest::Buf& buf = req.buffers[0];
    const uint32_t size = (req.normal[1] < buf.size) ? req.normal[1] : buf.size;

    pipe_write(channel, buf.addr, size);
    resp.set_result(0u);
}

void cmd_get_pipe_readable_size(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 1u) {
        resp.set_result(0xD900182Fu);
        return;
    }

    resp.set_result(0u);
    resp.add_value(pipe_readable_size(req.normal[0]));
}

void cmd_read_pipe(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 3u) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t channel = req.normal[0];
    const uint32_t size = req.normal[2];

    uint32_t out_addr = 0u;
    uint32_t out_size = 0u;

    if (!client_static_buffer(0, &out_addr, &out_size) || out_size == 0u) {
        resp.set_result(0u);
        resp.add_value(0u);
        return;
    }

    const uint32_t n = pipe_read(channel, (size < out_size) ? size : out_size, out_addr);

    resp.set_result(0u);
    resp.add_value(n);
    if (n > 0u) {
        resp.add_static_buffer(0, out_addr, n);
    }
}

} // namespace

namespace {

constexpr uint32_t kDspRamBase = 0x1FF00000u;
constexpr uint32_t kDspRamSize = 0x80000u;

void ensure_dsp_ram_mapped() {
    for (uint32_t page = kDspRamBase; page < kDspRamBase + kDspRamSize; page += 0x1000u) {
        if (!fab::mem_is_mapped(page)) {
            fab::mem_map(page, 0x1000u, true);
        }
    }
}

}  // namespace

namespace {

class DspService final : public Service {
public:
    DspService() : Service("dsp::DSP") {}

    bool has_command(uint32_t c) const override {
        switch (c) {
            case 0x0001u:
            case 0x0002u:
            case 0x0007u:
            case 0x000Cu:
            case 0x000Du:
            case 0x000Eu:
            case 0x000Fu:
            case 0x0010u:
            case 0x0011u:
            case 0x0012u:
            case 0x0013u:
            case 0x0014u:
            case 0x0015u:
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
                resp.set_result(0u);
                resp.add_value(1u);
                break;
            case 0x0002u:
                resp.set_result(0u);
                resp.add_value(1u);
                break;
            case 0x0007u:
                resp.set_result(0u);
                break;
            case 0x000Cu:
                ensure_dsp_ram_mapped();
                resp.set_result(0u);
                resp.add_value(0x1FF00000u + 2u * (req.normal.empty() ? 0u : req.normal[0]));
                break;
            case 0x000Du:
                cmd_write_process_pipe(req, resp);
                break;
            case 0x000Eu:
                cmd_read_pipe(req, resp);
                break;
            case 0x000Fu:
                cmd_get_pipe_readable_size(req, resp);
                break;
            case 0x0010u:
                cmd_read_pipe(req, resp);
                break;
            case 0x0011u:
                ensure_dsp_ram_mapped();
                resp.set_result(0u);
                resp.add_value(1u);
                break;
            case 0x0012u:
            case 0x0013u:
            case 0x0014u:
                resp.set_result(0u);
                break;
            case 0x0015u:
                cmd_register_interrupt_events(req, resp);
                break;
            case 0x0016u: {
                auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
                auto h = fab::kern::process_handle_table().add(ev);
                resp.set_result(0u);
                resp.add_copy_handle(h);
                break;
            }
            case 0x0017u:
                resp.set_result(0u);
                break;
            case 0x001Fu:
                resp.set_result(0u);
                resp.add_value(0u);
                break;
            default:
                resp.set_result(0xD900182Fu);
                break;
        }
    }
};

}  // namespace

std::shared_ptr<Service> make_dsp_service() { return std::make_shared<DspService>(); }

}  // namespace fab::hle
