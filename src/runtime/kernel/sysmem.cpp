#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>

#include "fabstyle/mem.h"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/kernel/svc.hpp"
#include "runtime/memory.hpp"

namespace fab::kern {



void update_shared_page_time() {
    using namespace std::chrono;
    const uint64_t time_ms = static_cast<uint64_t>(
        duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count()) + 2208988800000ull;
    const uint64_t tick = system_tick_now();

    const uint32_t sel = MEM_READ32(0x1FF81000u) & 1u;
    const uint32_t rec = (sel ^ 1u) ? 0x1FF81040u : 0x1FF81020u;

    const uint32_t dt_lo = static_cast<uint32_t>(time_ms & 0xFFFFFFFFull);
    const uint32_t dt_hi = static_cast<uint32_t>(time_ms >> 32);
    MEM_WRITE32(rec + 0, dt_lo);
    MEM_WRITE32(rec + 4, dt_hi);

    const uint32_t tk_lo = static_cast<uint32_t>(tick & 0xFFFFFFFFull);
    const uint32_t tk_hi = static_cast<uint32_t>(tick >> 32);
    MEM_WRITE32(rec + 8, tk_lo);
    MEM_WRITE32(rec + 12, tk_hi);

    MEM_WRITE32(0x1FF81000u, sel ^ 1u);
}

void init_system_memory(const SysConfig& cfg) {
    if (!fab::mem_is_mapped(0x1FF80000u)) fab::mem_map(0x1FF80000u, 0x1000, true);
    if (!fab::mem_is_mapped(0x1FF81000u)) fab::mem_map(0x1FF81000u, 0x1000, true);
    if (!fab::mem_is_mapped(fab::kern::kVramBase)) {
        fab::mem_map(fab::kern::kVramBase, fab::kern::kVramSize, true);
    }

    MEM_WRITE32(0x1FF80000u, cfg.kernel_version);
    MEM_WRITE32(0x1FF80030u, cfg.app_mem_type);
    MEM_WRITE32(0x1FF80040u, cfg.app_mem_size);
    MEM_WRITE32(0x1FF80060u, cfg.firm_version);

    std::memset(MEM_PTR(0x1FF81000u), 0, 0x1000);
    MEM_WRITE32(0x1FF81004u, 1u);
    update_shared_page_time();

    static std::atomic<bool> started{false};
    if (!started.exchange(true)) {
        std::thread([] {
            for (;;) {
                update_shared_page_time();
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }).detach();
    }
}

}  // namespace fab::kern
