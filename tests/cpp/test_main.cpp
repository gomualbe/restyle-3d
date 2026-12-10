#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"
#include <cstring>
#include "fabstyle/mem.h"
#include "fabstyle/cpu_context.h"
#include "runtime/memory.hpp"

// Subprocess mode used by the fault_reports_guest_address test: read an
// unmapped guest address; the fault handler must report it and exit(3).
static int fault_probe() {
    if (!fab::mem_init()) return 1;
    fab::fault_install(nullptr);
    // one entry at the lowest host address: every fault names guest function 0x00100000
    static const FuncEntry tab[] = {{0x00100000u, reinterpret_cast<GuestFunc>(uintptr_t{1})}};
    fab::fault_set_func_table(tab, 1);
    volatile uint32_t v = MEM_READ32(0x50000000u);
    (void)v;
    return 0;
}

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--fault-probe") == 0) return fault_probe();
    return doctest::Context(argc, argv).run();
}
