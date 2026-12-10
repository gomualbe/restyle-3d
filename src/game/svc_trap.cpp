#include <cstdint>
#include <cstdio>

#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"
#include "fabstyle/guest_control.h"

// M1 kernel trap: the first SVC is the halt point. The message format is fixed by the boot test.
// pc is the address of the SVC instruction.
extern "C" void svc_dispatch(CPUContext* c, uint32_t imm, uint32_t pc)
{
    fab_safe_point();
    char msg[160];
    std::snprintf(msg, sizeof msg, "SVC 0x%02X at 0x%08X r0=%08X r1=%08X r2=%08X r3=%08X",
                  imm, pc, c->r[0], c->r[1], c->r[2], c->r[3]);
    fab_guest_stop(FAB_STOP_HALTED, 0, msg);
}
