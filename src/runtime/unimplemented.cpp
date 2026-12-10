#include <cstdio>
#include <cstdlib>
#include <cstdint>

extern "C" void fab_unimplemented(uint32_t insn)
{
    std::fprintf(stderr, "unimplemented insn 0x%08X\n", insn);
    std::exit(4);
}

extern "C" void fab_fatal_thumb(uint32_t addr)
{
    std::fprintf(stderr, "unimplemented: thumb at 0x%08X\n", addr);
    std::exit(4);
}
