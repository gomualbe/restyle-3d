#include "doctest/doctest.h"
#include <cstring>
#include <initializer_list>
#include "fabstyle/dispatch.h"
#include "runtime/interpreter.hpp"
#include "runtime/memory.hpp"

static void native42(CPUContext* c) { c->r[0] = 42; }
static void native99(CPUContext* c) { c->r[0] = 99; }
extern "C" {
const FuncEntry g_func_table[] = { {0x00100200, native42}, {0x00100300, native99} };
const size_t g_func_count = sizeof g_func_table / sizeof g_func_table[0];
}
static uint32_t g_svc_imm = 0, g_svc_pc = 0;
extern "C" void svc_dispatch(CPUContext*, uint32_t imm, uint32_t pc) { g_svc_imm = imm; g_svc_pc = pc; }

static const uint32_t kStop = 0x00F00000;
static void load(uint32_t addr, std::initializer_list<uint32_t> w) {
    static bool ok = fab::mem_init();
    REQUIRE(ok);
    REQUIRE(fab::mem_map(0x00100000, 0x2000, true));
    REQUIRE(fab::mem_map(0x08000000, 0x2000, true));
    for (uint32_t x : w) { MEM_WRITE32(addr, x); addr += 4; }
}
static CPUContext mk() {
    CPUContext c; std::memset(&c, 0, sizeof c);
    c.r[13] = 0x08001000; c.r[14] = kStop; return c;
}

TEST_CASE("interp_loop_sum") {
    load(0x100000, {0xE3A00000, 0xE3A0100A, 0xE0800001, 0xE2511001, 0x1AFFFFFC, 0xE12FFF1E});
    CPUContext c = mk();
    fab::interp_run(&c, 0x100000, c.r[14]);
    CHECK(c.r[0] == 55);
}
TEST_CASE("interp_calls_native") {
    load(0x100100, {0xE52DE004, 0xEB00003D, 0xE49DF004});   // str lr,[sp,#-4]!; bl; ldr pc,[sp],#4
    CPUContext c = mk();
    fab::interp_run(&c, 0x100100, c.r[14]);
    CHECK(c.r[0] == 42);
}
TEST_CASE("dispatch_unknown_target_falls_back_to_interpreter") {
    load(0x100300, {0xE3A00001, 0xE3A00002, 0xE2800005, 0xE12FFF1E});
    CPUContext c = mk(); c.r[0] = 10;
    CHECK(lookup_func(0x100308) == nullptr);
    dispatch_indirect(&c, 0x100308);
    CHECK(c.r[0] == 15);
    CPUContext d = mk();
    dispatch_indirect(&d, 0x100300);   // registered: native
    CHECK(d.r[0] == 99);
}
TEST_CASE("svc_routed") {
    load(0x100400, {0xEF000028, 0xE12FFF1E});
    CPUContext c = mk();
    fab::interp_run(&c, 0x100400, c.r[14]);
    CHECK(g_svc_imm == 0x28);
    CHECK(g_svc_pc == 0x100400);
}
TEST_CASE("interp_recursive_sum_via_dispatch") {
    load(0x100500, {0xE3500000, 0x01A0F00E, 0xE92D4010, 0xE1A04000,
                    0xE2400001, 0xEBFFFFF9, 0xE0800004, 0xE8BD8010});
    CPUContext c = mk(); c.r[0] = 4;
    uint32_t sp = c.r[13];
    dispatch_indirect(&c, 0x100500);
    CHECK(c.r[0] == 10);
    CHECK(c.r[13] == sp);
}
TEST_CASE("lookup_func_binary_search") {
    CHECK(lookup_func(0x100200) == native42);
    CHECK(lookup_func(0x100300) == native99);
    CHECK(lookup_func(0x100204) == nullptr);
    CHECK(lookup_func(0) == nullptr);
}
