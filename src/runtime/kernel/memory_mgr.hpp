#ifndef FABSTYLE_RUNTIME_KERNEL_MEMORY_MGR_HPP
#define FABSTYLE_RUNTIME_KERNEL_MEMORY_MGR_HPP

#include <cstdint>

namespace fab::kern {

// Base virtual address of the 64 MiB heap region.
constexpr uint32_t kHeapBase = 0x08000000u;
// Size in bytes of the heap region.
constexpr uint32_t kHeapSize = 0x04000000u;
// Base virtual address of the 128 MiB linear (contiguous) mapping window.
constexpr uint32_t kLinearBase = 0x14000000u;
// Size in bytes of the linear mapping window.
constexpr uint32_t kLinearSize = 0x08000000u;
// Physical address backing the start of the linear mapping window.
constexpr uint32_t kLinearPhysBase = 0x20000000u;
// Base virtual address of the VRAM aperture.
constexpr uint32_t kVramBase = 0x1F000000u;
// Size in bytes of the VRAM aperture (6 MiB).
constexpr uint32_t kVramSize = 0x00600000u;
// Physical address backing the start of the VRAM aperture.
constexpr uint32_t kVramPhysBase = 0x18000000u;

// Translates a virtual address to its physical address; returns 0 if va lies outside the linear heap or VRAM.
uint32_t va_to_pa(uint32_t va);

// Translates a physical address to its virtual address; returns 0 if pa lies outside the linear heap or VRAM.
uint32_t pa_to_va(uint32_t pa);

// Kernel/system configuration describing application memory layout and versioning.
struct SysConfig {
    uint32_t kernel_version = 0x022E0000u;  // Config memory 0x1FF80000: {unk, revision, minor, major} = 2.46.0.
    uint32_t app_mem_type = 1u;         // Memory type selector for the application heap (e.g. RAM vs cart memory).
    uint32_t app_mem_size = 0x04000000u; // Size in bytes of the application heap.
    uint32_t firm_version = 0x022E0000u;  // FIRM version word at config memory 0x1FF80060.
};

// Initializes system memory, mapping config memory at 0x1FF80000 and the shared page at 0x1FF81000 (one 4 KiB page each).
void init_system_memory(const SysConfig& cfg);

// Refreshes the shared page date/time records (called periodically by a host thread).
void update_shared_page_time();

// Description of a mapped region returned by query_memory.
struct MemRegion {
    uint32_t base;   // Base virtual address of the region, aligned to its size.
    uint32_t size;   // Size in bytes of the region.
    uint32_t perm;   // Permission bits (read/write/execute) applied to the region.
    uint32_t state;  // Current mapping state (e.g. mapped, reserved, unmapped).
};

// Controls memory mappings for addr0..addr1; returns a result code and stores the resolved base in *out_addr when non-null.
uint32_t control_memory(uint32_t op, uint32_t addr0, uint32_t addr1, uint32_t size, uint32_t perm, uint32_t* out_addr);

// Queries the region containing addr and fills *out; returns a result code (non-zero when addr is unmapped).
uint32_t query_memory(uint32_t addr, MemRegion* out);

// Resets all memory mappings and allocations to their initial state.
void reset_memory_for_tests();

}  // namespace fab::kern

#endif  // FABSTYLE_RUNTIME_KERNEL_MEMORY_MGR_HPP
