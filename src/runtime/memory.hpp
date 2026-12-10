#pragma once
#include <cstdint>
#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"

namespace fab {

// Reserves 4 GiB + 64 KiB guard (so addr + up to 8 bytes never leaves the
// reservation) and sets g_mem_base. Idempotent.
bool mem_init();
// Commits [addr, addr+size) rounded out to 4 KiB pages.
bool mem_map(uint32_t addr, uint32_t size, bool writable);
void mem_unmap(uint32_t addr, uint32_t size);
bool mem_is_mapped(uint32_t addr);

// Installs a vectored exception handler that reports guest access violations
// ("GUEST FAULT addr=... last_pc_write=... host_rip=... guest_fn=...") on stderr and exits
// with code 5 (headless). current_ctx may be null.
void fault_install(CPUContext* (*current_ctx)());
// Optional: lets the fault report name the guest function (greatest host fn <= RIP).
// Called by the executable; the table is copied and sorted once.
void fault_set_func_table(const FuncEntry* tab, size_t n);

}  // namespace fab
