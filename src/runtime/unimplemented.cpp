#include <cstdio>
#include <cstdlib>
#include <cstdint>

extern "C" void fab_unimplemented(uint32_t insn)
{
    std::fprintf(stderr, "unimplemented insn 0x%08X\n", insn);
    std::exit(4);
}
