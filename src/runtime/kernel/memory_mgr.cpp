#include "runtime/kernel/memory_mgr.hpp"

#include <cstdint>
#include <map>

#include "runtime/memory.hpp"

namespace fab::kern {

namespace {

struct Alloc {
    uint32_t size;
    uint32_t perm;
};

std::map<uint32_t, Alloc> g_heap;
std::map<uint32_t, Alloc> g_linear;

bool overlaps(const std::map<uint32_t, Alloc>& m, uint32_t base, uint32_t size) {
    const uint64_t b = static_cast<uint64_t>(base);
    const uint64_t e = b + static_cast<uint64_t>(size);
    for (const auto& kv : m) {
        const uint64_t k = kv.first;
        const uint64_t ke = k + static_cast<uint64_t>(kv.second.size);
        if (b < ke && k < e) return true;
    }
    return false;
}

bool find_gap(const std::map<uint32_t, Alloc>& m, uint32_t region_base,
              uint32_t region_size, uint32_t size, uint32_t* out_base) {
    if (out_base == nullptr || size == 0u || size > region_size) return false;

    const uint64_t rend = static_cast<uint64_t>(region_base) + region_size;
    uint64_t cur = region_base;

    for (const auto& kv : m) {
        if (kv.first >= rend) break;                       // past the region
        const uint64_t aend = static_cast<uint64_t>(kv.first) + kv.second.size;
        if (aend <= cur) continue;                         // fully below cursor
        if (cur > kv.first) {                              // entry starts before cursor
            cur = aend;
            continue;
        }
        const uint64_t gap = static_cast<uint64_t>(kv.first) - cur;
        if (gap >= size) {                                 // first fit
            *out_base = static_cast<uint32_t>(cur);
            return true;
        }
        cur = aend;                                        // entry too small, skip it
    }

    if (rend - cur >= size) {                              // trailing gap
        *out_base = static_cast<uint32_t>(cur);
        return true;
    }
    return false;
}

void insert_alloc(std::map<uint32_t, Alloc>& m, uint32_t base, uint32_t size, uint32_t perm) {
    m[base] = Alloc{size, perm};
}

// Placeholder result codes (verify against 3dbrew).
static constexpr uint32_t kErrOutOfRange     = 0xD8E007FDu;
static constexpr uint32_t kErrInvalidAddress = 0xE0E01BF5u;

uint32_t commit_region(std::map<uint32_t, Alloc>& m, uint32_t region_base, uint32_t region_size,
                       uint32_t addr0, uint32_t size, uint32_t perm, uint32_t* out_base) {
    size = (size + 0xFFFu) & ~0xFFFu;
    if (size == 0 || size > region_size) return kErrOutOfRange;

    uint32_t base = addr0;
    if (addr0 == 0) {
        if (!find_gap(m, region_base, region_size, size, &base)) return kErrInvalidAddress;
    } else {
        const uint64_t lo = static_cast<uint64_t>(region_base);
        const uint64_t hi = lo + static_cast<uint64_t>(region_size);
        const uint64_t a  = static_cast<uint64_t>(base);
        if (a < lo || a + size > hi) return kErrInvalidAddress;
        if (overlaps(m, base, size)) return kErrInvalidAddress;
    }

    if ((base & 0xFFFu) != 0) return kErrInvalidAddress;
    if (!fab::mem_map(base, size, true)) return kErrOutOfRange;

    insert_alloc(m, base, size, perm);
    if (out_base) *out_base = base;
    return 0;
}

uint32_t free_region(std::map<uint32_t, Alloc>& m, uint32_t addr, uint32_t size) {
    // Page granularity (4 KiB) is assumed for the rounded size.
    const uint32_t kPage = 4096u;
    const uint32_t rounded = (size + kPage - 1u) / kPage * kPage;

    auto it = m.find(addr);
    if (it == m.end() || it->second.size != rounded) return kErrInvalidAddress;

    fab::mem_unmap(addr, it->second.size);
    m.erase(it);
    return 0u;
}

}  // namespace

uint32_t va_to_pa(uint32_t va) {
    const uint64_t v = static_cast<uint64_t>(va);
    if (v >= kLinearBase && v < static_cast<uint64_t>(kLinearBase) + kLinearSize)
        return static_cast<uint32_t>(v - kLinearBase + kLinearPhysBase);
    if (v >= kVramBase && v < static_cast<uint64_t>(kVramBase) + kVramSize)
        return static_cast<uint32_t>(v - kVramBase + kVramPhysBase);
    return 0;
}

uint32_t pa_to_va(uint32_t pa) {
    const uint64_t p = static_cast<uint64_t>(pa);
    if (p >= kLinearPhysBase && p < static_cast<uint64_t>(kLinearPhysBase) + kLinearSize)
        return static_cast<uint32_t>(p - kLinearPhysBase + kLinearBase);
    if (p >= kVramPhysBase && p < static_cast<uint64_t>(kVramPhysBase) + kVramSize)
        return static_cast<uint32_t>(p - kVramPhysBase + kVramBase);
    return 0;
}

uint32_t control_memory(uint32_t op, uint32_t addr0, uint32_t addr1,
                        uint32_t size, uint32_t perm, uint32_t* out_addr) {
    static constexpr uint32_t kErrInvalidEnum = 0xD8E007EDu;

    (void)addr1;  // unused by this entry point

    const bool linear = (op & 0x10000u) != 0;
    const uint32_t action = op & 0xFFu;

    auto& m     = linear ? g_linear : g_heap;
    const uint32_t rbase = linear ? kLinearBase : kHeapBase;
    const uint32_t rsize = linear ? kLinearSize : kHeapSize;

    switch (action) {
        case 3:  // COMMIT
            return commit_region(m, rbase, rsize, addr0, size, perm, out_addr);

        case 1: {  // FREE
            const uint32_t r = free_region(m, addr0, size);
            if (r == 0 && out_addr != nullptr) {
                *out_addr = addr0;
            }
            return r;
        }

        default:
            return kErrInvalidEnum;
    }
}


// Fills *out for the region containing addr; state 5 = heap (PRIVATE), 7 = linear (CONTINUOUS), 0 = free.
uint32_t query_memory(uint32_t addr, MemRegion* out) {
    if (out == nullptr) return 0xD8E007FDu;
    const std::map<uint32_t, Alloc>* maps[2] = {&g_heap, &g_linear};
    const uint32_t states[2] = {5u /*MEMSTATE_PRIVATE*/, 7u /*MEMSTATE_CONTINUOUS*/};
    for (size_t i = 0; i < 2; ++i) {
        const std::map<uint32_t, Alloc>* m = maps[i];
        auto it = m->upper_bound(addr);
        if (it == m->begin()) continue;
        --it;
        const uint32_t key = it->first;
        const Alloc& a = it->second;
        const uint64_t end = static_cast<uint64_t>(key) + a.size;
        if (static_cast<uint64_t>(addr) < end) {
            out->base = key; out->size = a.size; out->perm = a.perm; out->state = states[i]; return 0;
        }
    }
    out->base = addr & ~0xFFFu; out->size = 0x1000u; out->perm = 0; out->state = 0;
    return 0;
}

void reset_memory_for_tests() {
    g_heap.clear();
    g_linear.clear();
}

}  // namespace fab::kern
