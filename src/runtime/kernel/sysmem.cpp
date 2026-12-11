#include <cstdint>
#include <cstring>

#include "fabstyle/mem.h"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/memory.hpp"

namespace fab::kern {

void init_system_memory(const SysConfig& cfg) {
    if (!fab::mem_is_mapped(0x1FF80000u)) {
        fab::mem_map(0x1FF80000u, 0x1000u, true);
    }
    if (!fab::mem_is_mapped(0x1FF81000u)) {
        fab::mem_map(0x1FF81000u, 0x1000u, true);
    }

    MEM_WRITE32(0x1FF80000u, cfg.kernel_version);
    MEM_WRITE32(0x1FF80004u, static_cast<uint32_t>(cfg.app_mem_type));
    MEM_WRITE32(0x1FF80008u, static_cast<uint32_t>(cfg.app_mem_size));

    std::memset(MEM_PTR(0x1FF81000u), 0, 0x1000);
}

}  // namespace fab::kern
