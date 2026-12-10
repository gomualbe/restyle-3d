#include <cstdint>
#include <cstdio>
#include "fabstyle/guest_control.h"

// Exit code 4: unimplemented instruction or Thumb target (headless); a fault in windowed mode.
extern "C" void fab_unimplemented(uint32_t insn)
{
    char msg[64];
    std::snprintf(msg, sizeof msg, "unimplemented insn 0x%08X", insn);
    fab_guest_stop(FAB_STOP_FAULTED, 4, msg);
}

extern "C" void fab_fatal_thumb(uint32_t addr)
{
    char msg[64];
    std::snprintf(msg, sizeof msg, "unimplemented: thumb at 0x%08X", addr);
    fab_guest_stop(FAB_STOP_FAULTED, 4, msg);
}
