#include "runtime/memory.hpp"
#include <windows.h>
#include "fabstyle/mem.h"

extern "C" uint8_t* g_mem_base = nullptr;

namespace fab {

static constexpr uint64_t kPage = 0x1000;
static constexpr uint64_t kReserve = 0x100000000ull + 0x10000ull;

bool mem_init() {
    if (g_mem_base) return true;
    void* p = VirtualAlloc(nullptr, kReserve, MEM_RESERVE, PAGE_NOACCESS);
    if (!p) return false;
    g_mem_base = static_cast<uint8_t*>(p);
    return true;
}

static bool page_range(uint32_t addr, uint32_t size, uint64_t& start, uint64_t& len) {
    if (size == 0) return false;
    start = addr & ~(kPage - 1);
    uint64_t end = (static_cast<uint64_t>(addr) + size + kPage - 1) & ~(kPage - 1);
    if (end > 0x100000000ull) end = 0x100000000ull;
    len = end - start;
    return true;
}

bool mem_map(uint32_t addr, uint32_t size, bool writable) {
    uint64_t start, len;
    if (!g_mem_base || !page_range(addr, size, start, len)) return false;
    return VirtualAlloc(g_mem_base + start, static_cast<SIZE_T>(len), MEM_COMMIT,
                        writable ? PAGE_READWRITE : PAGE_READONLY) != nullptr;
}

void mem_unmap(uint32_t addr, uint32_t size) {
    uint64_t start, len;
    if (!g_mem_base || !page_range(addr, size, start, len)) return;
    VirtualFree(g_mem_base + start, static_cast<SIZE_T>(len), MEM_DECOMMIT);
}

bool mem_is_mapped(uint32_t addr) {
    if (!g_mem_base) return false;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(g_mem_base + addr, &mbi, sizeof(mbi))) return false;
    return mbi.State == MEM_COMMIT;
}

}  // namespace fab
