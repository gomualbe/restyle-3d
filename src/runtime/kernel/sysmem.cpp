#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>

#include "fabstyle/mem.h"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/memory.hpp"

namespace fab::kern {

static constexpr uint64_t kTickRate = 268111856ull;

void update_shared_page_time() {
    static const auto epoch = std::chrono::steady_clock::now();
    const uint64_t ns =
        (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
                      std::chrono::steady_clock::now() - epoch).count();
    const uint64_t tick = (ns / 1000000000ull) * kTickRate +
                          (ns % 1000000000ull) * kTickRate / 1000000000ull;

    const uint64_t time_ms =
        (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::system_clock::now().time_since_epoch())
                      .count() +
        2208988800000ull;

    const uint32_t sel = MEM_READ32(0x1FF81000u) & 1u;
    const uint32_t rec = (sel ^ 1u) ? 0x1FF81040u : 0x1FF81020u;

    MEM_WRITE32(rec + 0u, (uint32_t)(tick & 0xFFFFFFFFull));
    MEM_WRITE32(rec + 4u, (uint32_t)(tick >> 32));
    MEM_WRITE32(rec + 8u, (uint32_t)(time_ms & 0xFFFFFFFFull));
    MEM_WRITE32(rec + 12u, (uint32_t)(time_ms >> 32));

    MEM_WRITE32(0x1FF81000u, sel ^ 1u);
}

void init_system_memory(const SysConfig& cfg) {
    if (!fab::mem_is_mapped(0x1FF80000u)) fab::mem_map(0x1FF80000u, 0x1000, true);
    if (!fab::mem_is_mapped(0x1FF81000u)) fab::mem_map(0x1FF81000u, 0x1000, true);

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
