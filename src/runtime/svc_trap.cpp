#include <cstdio>
#include <cstdlib>
#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"

// Provisional svc_dispatch for milestone M1 (replaced in Plan 2): report the first SVC and stop.
// pc is the address of the SVC instruction.
extern "C" void svc_dispatch(CPUContext* c, uint32_t imm, uint32_t pc)
{
    std::printf("SVC 0x%02X at 0x%08X r0=%08X r1=%08X r2=%08X r3=%08X\n",
                imm, pc, c->r[0], c->r[1], c->r[2], c->r[3]);
    std::fflush(stdout);
    std::exit(0);
}
