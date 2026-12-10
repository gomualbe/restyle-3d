#include "doctest/doctest.h"
#include <cstring>
#include <cmath>
#include <xmmintrin.h>
#include "fabstyle/arm_exec.h"
#include "runtime/memory.hpp"

// Every encoding below was checked with capstone.

static void ensure_mem() {
    static bool ok = fab::mem_init();
    REQUIRE(ok);
    static bool m = fab::mem_map(0x08000000, 0x2000, true);
    REQUIRE(m);
}
static CPUContext mk() { CPUContext c; std::memset(&c, 0, sizeof c); return c; }
static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bf(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static double db(uint64_t u) { double f; std::memcpy(&f, &u, 8); return f; }
static uint64_t bd(double f) { uint64_t u; std::memcpy(&u, &f, 8); return u; }

// Restores the host MXCSR when a test that mirrors FPSCR into it ends.
struct FpGuard {
    unsigned saved = _mm_getcsr();
    ~FpGuard() { _mm_setcsr(saved); }
};
static void SYNC(const CPUContext& c) { arm_fpenv_sync(&c); }
// Opaque to the optimiser: clang would otherwise constant-fold the native FP op with the default
// rounding mode / without FTZ (LLVM does not model the dynamic MXCSR for exact results).
#if defined(_MSC_VER) && !defined(__clang__)
#define NOINLINE __declspec(noinline)
#else
#define NOINLINE __attribute__((noinline))
#endif
static NOINLINE void vx(CPUContext* c, uint32_t insn) { arm_exec_vfp(c, insn, 8); }

// ---------------------------------------------------------------- media
TEST_CASE("uadd8_ge") {
    CPUContext c = mk(); c.r[1] = 0x80FF0102; c.r[2] = 0x80010203;
    arm_exec_media(&c, 0xE6510F92u, 8);              // uadd8 r0,r1,r2
    CHECK(c.r[0] == 0x00000305u); CHECK(c.ge == 0xCu);
}
TEST_CASE("sadd16_ge") {
    CPUContext c = mk(); c.r[1] = 0x7FFF0001; c.r[2] = 0x00010001;
    arm_exec_media(&c, 0xE6110F12u, 8);              // sadd16 r0,r1,r2
    CHECK(c.r[0] == 0x80000002u); CHECK(c.ge == 0xFu);
    c.r[1] = 0x80000001; c.r[2] = 0x80000001;
    arm_exec_media(&c, 0xE6110F12u, 8);
    CHECK(c.r[0] == 2u); CHECK(c.ge == 0x3u);
}
TEST_CASE("qadd8_saturates_no_ge_no_q") {
    CPUContext c = mk(); c.r[1] = 0x7F80017F; c.r[2] = 0x0180017F; c.ge = 0xA;
    arm_exec_media(&c, 0xE6210F92u, 8);              // qadd8 r0,r1,r2
    CHECK(c.r[0] == 0x7F80027Fu); CHECK(c.ge == 0xAu); CHECK(c.q == 0);
}
TEST_CASE("uhadd16") {
    CPUContext c = mk(); c.r[1] = 0xFFFF0003; c.r[2] = 0x00010004;
    arm_exec_media(&c, 0xE6710F12u, 8);              // uhadd16 r0,r1,r2
    CHECK(c.r[0] == 0x80000003u);
}
TEST_CASE("usub8_ge") {
    CPUContext c = mk(); c.r[1] = 0x05030201; c.r[2] = 0x01040202;
    arm_exec_media(&c, 0xE6510FF2u, 8);              // usub8 r0,r1,r2
    CHECK(c.r[0] == 0x04FF00FFu); CHECK(c.ge == 0xAu);
}
TEST_CASE("sel") {
    CPUContext c = mk(); c.r[1] = 0x11223344; c.r[2] = 0xAABBCCDD; c.ge = 0x5;
    arm_exec_media(&c, 0xE6810FB2u, 8);              // sel r0,r1,r2
    CHECK(c.r[0] == 0xAA22CC44u);
}
TEST_CASE("ssat_usat") {
    CPUContext c = mk(); c.r[1] = 300;
    arm_exec_media(&c, 0xE6A70011u, 8);              // ssat r0,#8,r1
    CHECK(c.r[0] == 127u); CHECK(c.q == 1);
    c.q = 0; c.r[1] = (uint32_t)-300;
    arm_exec_media(&c, 0xE6A70011u, 8);
    CHECK(c.r[0] == 0xFFFFFF80u); CHECK(c.q == 1);
    c.q = 0; c.r[1] = 5;
    arm_exec_media(&c, 0xE6A70011u, 8);
    CHECK(c.r[0] == 5u); CHECK(c.q == 0);
    c.r[1] = 300;
    arm_exec_media(&c, 0xE6E80011u, 8);              // usat r0,#8,r1
    CHECK(c.r[0] == 255u); CHECK(c.q == 1);
    c.q = 0; c.r[1] = (uint32_t)-5;
    arm_exec_media(&c, 0xE6E80011u, 8);
    CHECK(c.r[0] == 0u); CHECK(c.q == 1);
}
TEST_CASE("ssat16_usat16") {
    CPUContext c = mk(); c.r[1] = 0x012CFF00;
    arm_exec_media(&c, 0xE6A70F31u, 8);              // ssat16 r0,#8,r1
    CHECK(c.r[0] == 0x007FFF80u); CHECK(c.q == 1);
    c.q = 0;
    arm_exec_media(&c, 0xE6E80F31u, 8);              // usat16 r0,#8,r1
    CHECK(c.r[0] == 0x00FF0000u); CHECK(c.q == 1);
}
TEST_CASE("rev_family") {
    CPUContext c = mk(); c.r[1] = 0x11223344;
    arm_exec_media(&c, 0xE6BF0F31u, 8);              // rev
    CHECK(c.r[0] == 0x44332211u);
    arm_exec_media(&c, 0xE6BF0FB1u, 8);              // rev16
    CHECK(c.r[0] == 0x22114433u);
    c.r[1] = 0x1234FF80;
    arm_exec_media(&c, 0xE6FF0FB1u, 8);              // revsh
    CHECK(c.r[0] == 0xFFFF80FFu);
}
TEST_CASE("extend_family") {
    CPUContext c = mk(); c.r[1] = 0x1234ABCD;
    arm_exec_media(&c, 0xE6EF0071u, 8);              // uxtb r0,r1
    CHECK(c.r[0] == 0xCDu);
    arm_exec_media(&c, 0xE6CF0071u, 8);              // uxtb16 r0,r1
    CHECK(c.r[0] == 0x003400CDu);
    c.r[1] = 0x8000; c.r[2] = 0x10000;
    arm_exec_media(&c, 0xE6B20071u, 8);              // sxtah r0,r2,r1
    CHECK(c.r[0] == 0x8000u);
    c.r[1] = 0x00008100;
    arm_exec_media(&c, 0xE6AF0471u, 8);              // sxtb r0,r1,ror #8
    CHECK(c.r[0] == 0xFFFFFF81u);
}
TEST_CASE("pkh") {
    CPUContext c = mk(); c.r[1] = 0x1111AAAA; c.r[2] = 0x00BBCC00;
    arm_exec_media(&c, 0xE6810412u, 8);              // pkhbt r0,r1,r2,lsl #8
    CHECK(c.r[0] == 0xBBCCAAAAu);
    c.r[2] = 0x8000BB00;
    arm_exec_media(&c, 0xE6810452u, 8);              // pkhtb r0,r1,r2,asr #8
    CHECK(c.r[0] == 0x111100BBu);
}
TEST_CASE("dual_multiplies") {
    CPUContext c = mk(); c.r[1] = 0x00030002; c.r[2] = 0x00050004; c.r[3] = 10;
    arm_exec_media(&c, 0xE7003211u, 8);              // smlad r0,r1,r2,r3
    CHECK(c.r[0] == 33u);
    arm_exec_media(&c, 0xE7003231u, 8);              // smladx
    CHECK(c.r[0] == 32u);
    arm_exec_media(&c, 0xE700F211u, 8);              // smuad
    CHECK(c.r[0] == 23u);
    arm_exec_media(&c, 0xE7003251u, 8);              // smlsd
    CHECK(c.r[0] == 3u);
    c.r[1] = c.r[2] = 0x80008000; c.r[3] = 0;
    arm_exec_media(&c, 0xE7003211u, 8);
    CHECK(c.r[0] == 0x80000000u); CHECK(c.q == 1);
}
TEST_CASE("smlald_smlsld") {
    CPUContext c = mk(); c.r[1] = 0x00030002; c.r[2] = 0x00050004;
    c.r[0] = 0xFFFFFFF0u; c.r[3] = 1;                // RdLo=r0, RdHi=r3
    arm_exec_media(&c, 0xE7430211u, 8);              // smlald r0,r3,r1,r2
    CHECK(c.r[0] == 7u); CHECK(c.r[3] == 2u);
    c.r[0] = 0xFFFFFFF0u; c.r[3] = 1;
    arm_exec_media(&c, 0xE7430251u, 8);              // smlsld r0,r3,r1,r2
    CHECK(c.r[0] == 0xFFFFFFE9u); CHECK(c.r[3] == 1u);
}
TEST_CASE("smmul_family") {
    CPUContext c = mk(); c.r[1] = 0x40000000; c.r[2] = 8; c.r[3] = 5;
    arm_exec_media(&c, 0xE750F211u, 8);              // smmul
    CHECK(c.r[0] == 2u);
    arm_exec_media(&c, 0xE7503211u, 8);              // smmla
    CHECK(c.r[0] == 7u);
    c.r[3] = 10;
    arm_exec_media(&c, 0xE75032D1u, 8);              // smmls
    CHECK(c.r[0] == 8u);
    c.r[1] = 1; c.r[2] = 0x80000000u;
    arm_exec_media(&c, 0xE750F211u, 8);
    CHECK(c.r[0] == 0xFFFFFFFFu);
    arm_exec_media(&c, 0xE750F231u, 8);              // smmulr
    CHECK(c.r[0] == 0u);
}
TEST_CASE("smmla_smmls_64bit_wraparound") {
    CPUContext c = mk();
    // smmla: Ra=0x7FFFFFFF, Rn=Rm=0x80000000: (0x7FFFFFFF<<32) + 2^62 wraps modulo 2^64
    c.r[1] = 0x80000000u; c.r[2] = 0x80000000u; c.r[3] = 0x7FFFFFFFu;
    arm_exec_media(&c, 0xE7503211u, 8);              // smmla r0,r1,r2,r3
    CHECK(c.r[0] == 0xBFFFFFFFu);
    arm_exec_media(&c, 0xE7503231u, 8);              // smmlar: + 0x80000000 before the top word
    CHECK(c.r[0] == 0xBFFFFFFFu);
    // smmls: Ra=0x80000000, product = +2^62: (0x80000000<<32) - 2^62 = 0x4000000000000000
    c.r[1] = 0x80000000u; c.r[2] = 0x80000000u; c.r[3] = 0x80000000u;
    arm_exec_media(&c, 0xE75032D1u, 8);              // smmls r0,r1,r2,r3
    CHECK(c.r[0] == 0x40000000u);
    // smmls with a negative-product wrap: Ra=0x80000000, Rn=0x7FFFFFFF, Rm=0x7FFFFFFF
    c.r[1] = 0x7FFFFFFFu; c.r[2] = 0x7FFFFFFFu;
    arm_exec_media(&c, 0xE75032D1u, 8);
    CHECK(c.r[0] == 0x40000000u);                    // (2^63 - (2^62 - 2^32 + 1)) = 2^62 + 0xFFFFFFFF
}
TEST_CASE("usad8") {
    CPUContext c = mk(); c.r[1] = 0x01020304; c.r[2] = 0x04030201; c.r[3] = 100;
    arm_exec_media(&c, 0xE780F211u, 8);
    CHECK(c.r[0] == 8u);
    arm_exec_media(&c, 0xE7803211u, 8);
    CHECK(c.r[0] == 108u);
}
TEST_CASE("qadd_qsub_qdadd_qdsub") {
    CPUContext c = mk(); c.r[1] = 0x7FFFFFFF; c.r[2] = 1;
    arm_exec_media(&c, 0xE1020051u, 8);              // qadd r0,r1,r2
    CHECK(c.r[0] == 0x7FFFFFFFu); CHECK(c.q == 1);
    c.q = 0; c.r[1] = 0x80000000u;
    arm_exec_media(&c, 0xE1220051u, 8);              // qsub: r1 - r2
    CHECK(c.r[0] == 0x80000000u); CHECK(c.q == 1);
    c.q = 0; c.r[1] = 0; c.r[2] = 0x40000000;
    arm_exec_media(&c, 0xE1420051u, 8);              // qdadd
    CHECK(c.r[0] == 0x7FFFFFFFu); CHECK(c.q == 1);
    c.q = 0;
    arm_exec_media(&c, 0xE1620051u, 8);              // qdsub
    CHECK(c.r[0] == 0x80000001u); CHECK(c.q == 1);
    c.q = 0; c.r[1] = 3; c.r[2] = 4;
    arm_exec_media(&c, 0xE1020051u, 8);
    CHECK(c.r[0] == 7u); CHECK(c.q == 0);
}

// ---------------------------------------------------------------- exclusives
TEST_CASE("strex_fail_without_monitor") {
    ensure_mem();
    CPUContext c = mk(); c.r[1] = 0x08000100; c.r[2] = 0xDEADBEEF; c.r[3] = 77;
    MEM_WRITE32(0x08000100, 0x11223344);
    arm_exec_excl(&c, 0xE1813F92u, 8);               // strex r3,r2,[r1]
    CHECK(c.r[3] == 1u); CHECK(MEM_READ32(0x08000100) == 0x11223344u);
}
TEST_CASE("ldrex_strex_pair") {
    ensure_mem();
    CPUContext c = mk(); c.r[1] = 0x08000100; c.r[2] = 0xDEADBEEF;
    MEM_WRITE32(0x08000100, 0x11223344);
    arm_exec_excl(&c, 0xE1910F9Fu, 8);               // ldrex r0,[r1]
    CHECK(c.r[0] == 0x11223344u);
    arm_exec_excl(&c, 0xE1813F92u, 8);
    CHECK(c.r[3] == 0u); CHECK(MEM_READ32(0x08000100) == 0xDEADBEEFu);
    c.r[2] = 5;
    arm_exec_excl(&c, 0xE1813F92u, 8);               // monitor consumed
    CHECK(c.r[3] == 1u); CHECK(MEM_READ32(0x08000100) == 0xDEADBEEFu);
    arm_exec_excl(&c, 0xE1910F9Fu, 8);
    c.r[1] = 0x08000104;                             // different address
    arm_exec_excl(&c, 0xE1813F92u, 8);
    CHECK(c.r[3] == 1u);
    c.r[1] = 0x08000100;
    arm_exec_excl(&c, 0xE1910F9Fu, 8);
    arm_exec_excl(&c, 0xF57FF01Fu, 8);               // clrex
    arm_exec_excl(&c, 0xE1813F92u, 8);
    CHECK(c.r[3] == 1u); CHECK(MEM_READ32(0x08000100) == 0xDEADBEEFu);
}
TEST_CASE("ldrex_strex_byte_half_dword") {
    ensure_mem();
    CPUContext c = mk(); c.r[1] = 0x08000200; c.r[2] = 0xAABBCCDD;
    MEM_WRITE32(0x08000200, 0x80706050); MEM_WRITE32(0x08000204, 0x44332211);
    arm_exec_excl(&c, 0xE1D10F9Fu, 8);               // ldrexb r0,[r1]
    CHECK(c.r[0] == 0x50u);
    arm_exec_excl(&c, 0xE1C13F92u, 8);               // strexb r3,r2,[r1]
    CHECK(c.r[3] == 0u); CHECK(MEM_READ32(0x08000200) == 0x807060DDu);
    arm_exec_excl(&c, 0xE1F10F9Fu, 8);               // ldrexh r0,[r1]
    CHECK(c.r[0] == 0x60DDu);
    arm_exec_excl(&c, 0xE1E13F92u, 8);               // strexh r3,r2,[r1]
    CHECK(c.r[3] == 0u); CHECK(MEM_READ32(0x08000200) == 0x8070CCDDu);
    arm_exec_excl(&c, 0xE1B14F9Fu, 8);               // ldrexd r4,r5,[r1]
    CHECK(c.r[4] == 0x8070CCDDu); CHECK(c.r[5] == 0x44332211u);
    c.r[2] = 0x01; c.r[3] = 0x02;
    arm_exec_excl(&c, 0xE1A10F92u, 8);               // strexd r0,r2,r3,[r1]
    CHECK(c.r[0] == 0u); CHECK(MEM_READ32(0x08000200) == 1u); CHECK(MEM_READ32(0x08000204) == 2u);
}

// ---------------------------------------------------------------- CP15
TEST_CASE("mrc_tls") {
    CPUContext c = mk(); c.tls = 0x1FF82000;
    arm_exec_cp15(&c, 0xEE1D0F70u, 8);               // mrc p15,0,r0,c13,c0,3
    CHECK(c.r[0] == 0x1FF82000u);
    arm_exec_cp15(&c, 0xEE1D4F70u, 8);               // same into r4
    CHECK(c.r[4] == 0x1FF82000u);
}
TEST_CASE("cp15_barriers_are_nops") {
    CPUContext c = mk(); c.r[0] = 0x1234;
    CPUContext d = c;
    arm_exec_cp15(&c, 0xEE070F9Au, 8);               // mcr p15,0,r0,c7,c10,4
    arm_exec_cp15(&c, 0xEE070FBAu, 8);               // c7,c10,5
    arm_exec_cp15(&c, 0xEE070F95u, 8);               // c7,c5,4
    CHECK(std::memcmp(&c, &d, sizeof c) == 0);
}

// ---------------------------------------------------------------- VFP
TEST_CASE("vadd_f32") {
    CPUContext c = mk(); c.vfp.s[1] = 1.5f; c.vfp.s[2] = 2.25f;
    arm_exec_vfp(&c, 0xEE300A81u, 8);                // vadd.f32 s0,s1,s2
    CHECK(c.vfp.s[0] == 3.75f);
}
TEST_CASE("vfp_arith_f32") {
    CPUContext c = mk(); c.vfp.s[1] = 6.0f; c.vfp.s[2] = 4.0f;
    arm_exec_vfp(&c, 0xEE300AC1u, 8);  CHECK(c.vfp.s[0] == 2.0f);     // vsub
    arm_exec_vfp(&c, 0xEE200A81u, 8);  CHECK(c.vfp.s[0] == 24.0f);    // vmul
    arm_exec_vfp(&c, 0xEE200AC1u, 8);  CHECK(c.vfp.s[0] == -24.0f);   // vnmul
    arm_exec_vfp(&c, 0xEE800A81u, 8);  CHECK(c.vfp.s[0] == 1.5f);     // vdiv
    c.vfp.s[0] = 10.0f;
    arm_exec_vfp(&c, 0xEE000A81u, 8);  CHECK(c.vfp.s[0] == 34.0f);    // vmla: d + n*m
    c.vfp.s[0] = 10.0f;
    arm_exec_vfp(&c, 0xEE000AC1u, 8);  CHECK(c.vfp.s[0] == -14.0f);   // vmls: d - n*m
    c.vfp.s[0] = 10.0f;
    arm_exec_vfp(&c, 0xEE100AC1u, 8);  CHECK(c.vfp.s[0] == -34.0f);   // vnmla: -d - n*m
    c.vfp.s[0] = 10.0f;
    arm_exec_vfp(&c, 0xEE100A81u, 8);  CHECK(c.vfp.s[0] == 14.0f);    // vnmls: -d + n*m
}
TEST_CASE("vfp_unary_f32") {
    CPUContext c = mk(); c.vfp.s[1] = -9.0f;
    arm_exec_vfp(&c, 0xEEB00AE0u, 8);  CHECK(c.vfp.s[0] == 9.0f);     // vabs
    arm_exec_vfp(&c, 0xEEB10A60u, 8);  CHECK(c.vfp.s[0] == 9.0f);     // vneg of -9
    c.vfp.s[1] = 16.0f;
    arm_exec_vfp(&c, 0xEEB10AE0u, 8);  CHECK(c.vfp.s[0] == 4.0f);     // vsqrt
    arm_exec_vfp(&c, 0xEEB00A60u, 8);  CHECK(c.vfp.s[0] == 16.0f);    // vmov
    c.vfp.s[1] = -1.0f;
    arm_exec_vfp(&c, 0xEEB10AE0u, 8);
    CHECK(c.vfp.u32[0] == 0x7FC00000u);                               // sqrt(-1) -> default NaN
}
TEST_CASE("vfp_f64") {
    CPUContext c = mk(); c.vfp.d[1] = 1.5; c.vfp.d[2] = 2.25;
    arm_exec_vfp(&c, 0xEE310B02u, 8);                // vadd.f64 d0,d1,d2
    CHECK(c.vfp.d[0] == 3.75);
    c.vfp.d[1] = 49.0;
    arm_exec_vfp(&c, 0xEEB10BC1u, 8);                // vsqrt.f64 d0,d1
    CHECK(c.vfp.d[0] == 7.0);
    arm_exec_vfp(&c, 0xEEB00B41u, 8);                // vmov.f64 d0,d1
    CHECK(c.vfp.d[0] == 49.0);
}
TEST_CASE("vmov_imm") {
    CPUContext c = mk();
    arm_exec_vfp(&c, 0xEEB70A00u, 8);                // vmov.f32 s0,#1.0
    CHECK(c.vfp.s[0] == 1.0f);
    arm_exec_vfp(&c, 0xEEB70B00u, 8);                // vmov.f64 d0,#1.0
    CHECK(c.vfp.d[0] == 1.0);
}
TEST_CASE("vcmp_flags") {
    CPUContext c = mk(); c.vfp.s[0] = 1.0f; c.vfp.s[1] = 2.0f;
    arm_exec_vfp(&c, 0xEEB40A60u, 8);                // vcmp.f32 s0,s1
    arm_exec_vfp(&c, 0xEEF1FA10u, 8);                // vmrs APSR_nzcv,fpscr
    CHECK(c.n == 1); CHECK(c.z == 0); CHECK(c.c == 0); CHECK(c.v == 0);
    c.vfp.s[1] = 1.0f;
    arm_exec_vfp(&c, 0xEEB40A60u, 8); arm_exec_vfp(&c, 0xEEF1FA10u, 8);
    CHECK(c.n == 0); CHECK(c.z == 1); CHECK(c.c == 1); CHECK(c.v == 0);
    c.vfp.s[1] = 0.5f;
    arm_exec_vfp(&c, 0xEEB40A60u, 8); arm_exec_vfp(&c, 0xEEF1FA10u, 8);
    CHECK(c.n == 0); CHECK(c.z == 0); CHECK(c.c == 1); CHECK(c.v == 0);
    c.vfp.u32[1] = 0x7FC00000;
    arm_exec_vfp(&c, 0xEEB40A60u, 8); arm_exec_vfp(&c, 0xEEF1FA10u, 8);
    CHECK(c.n == 0); CHECK(c.z == 0); CHECK(c.c == 1); CHECK(c.v == 1);
    arm_exec_vfp(&c, 0xEEB40AE0u, 8); arm_exec_vfp(&c, 0xEEF1FA10u, 8);   // vcmpe
    CHECK(c.c == 1); CHECK(c.v == 1);
    c.vfp.s[0] = 0.0f;
    arm_exec_vfp(&c, 0xEEB50A40u, 8); arm_exec_vfp(&c, 0xEEF1FA10u, 8);   // vcmp s0,#0
    CHECK(c.n == 0); CHECK(c.z == 1); CHECK(c.c == 1); CHECK(c.v == 0);
    c.vfp.d[0] = -1.0;
    arm_exec_vfp(&c, 0xEEB50B40u, 8); arm_exec_vfp(&c, 0xEEF1FA10u, 8);   // vcmp.f64 d0,#0
    CHECK(c.n == 1); CHECK(c.z == 0); CHECK(c.c == 0); CHECK(c.v == 0);
}
TEST_CASE("vmrs_vmsr_fpscr") {
    FpGuard g;
    CPUContext c = mk(); c.r[0] = 0x03C00000;
    arm_exec_vfp(&c, 0xEEE10A10u, 8);                // vmsr fpscr,r0
    CHECK(c.fpscr == 0x03C00000u);
    c.r[0] = 0;
    arm_exec_vfp(&c, 0xEEF10A10u, 8);                // vmrs r0,fpscr
    CHECK(c.r[0] == 0x03C00000u);
}
TEST_CASE("vcvt_round_to_zero") {
    CPUContext c = mk(); c.vfp.s[1] = -2.7f;
    arm_exec_vfp(&c, 0xEEBD0AE0u, 8);                // vcvt.s32.f32 s0,s1
    CHECK((int32_t)c.vfp.u32[0] == -2);
    c.vfp.s[1] = 3.99f;
    arm_exec_vfp(&c, 0xEEBD0AE0u, 8);
    CHECK((int32_t)c.vfp.u32[0] == 3);
}
TEST_CASE("vcvt_saturation") {
    CPUContext c = mk();
    c.vfp.s[1] = 3e9f;
    arm_exec_vfp(&c, 0xEEBD0AE0u, 8);  CHECK(c.vfp.u32[0] == 0x7FFFFFFFu);
    arm_exec_vfp(&c, 0xEEBC0AE0u, 8);  CHECK(c.vfp.u32[0] == 3000000000u);   // u32
    c.vfp.s[1] = -3e9f;
    arm_exec_vfp(&c, 0xEEBD0AE0u, 8);  CHECK(c.vfp.u32[0] == 0x80000000u);
    c.vfp.s[1] = -1.0f;
    arm_exec_vfp(&c, 0xEEBC0AE0u, 8);  CHECK(c.vfp.u32[0] == 0u);
    c.vfp.u32[1] = 0x7FC00000;
    arm_exec_vfp(&c, 0xEEBD0AE0u, 8);  CHECK(c.vfp.u32[0] == 0u);            // NaN -> 0
    c.vfp.u32[1] = 0x7F800000;
    arm_exec_vfp(&c, 0xEEBD0AE0u, 8);  CHECK(c.vfp.u32[0] == 0x7FFFFFFFu);   // +inf
}
TEST_CASE("vcvtr_uses_fpscr_rounding") {
    FpGuard g;
    CPUContext c = mk(); c.vfp.s[1] = 2.5f;
    arm_exec_vfp(&c, 0xEEBD0A60u, 8);                // vcvtr.s32.f32, RN: ties to even
    CHECK((int32_t)c.vfp.u32[0] == 2);
    c.vfp.s[1] = 3.5f;
    arm_exec_vfp(&c, 0xEEBD0A60u, 8);  CHECK((int32_t)c.vfp.u32[0] == 4);
    c.fpscr = 1u << 22; c.vfp.s[1] = 2.1f;           // RP
    arm_exec_vfp(&c, 0xEEBD0A60u, 8);  CHECK((int32_t)c.vfp.u32[0] == 3);
    c.fpscr = 2u << 22; c.vfp.s[1] = -2.1f;          // RM
    arm_exec_vfp(&c, 0xEEBD0A60u, 8);  CHECK((int32_t)c.vfp.u32[0] == -3);
    c.fpscr = 3u << 22; c.vfp.s[1] = -2.9f;          // RZ
    arm_exec_vfp(&c, 0xEEBD0A60u, 8);  CHECK((int32_t)c.vfp.u32[0] == -2);
}
TEST_CASE("vcvt_int_to_float_and_precision") {
    CPUContext c = mk(); c.vfp.u32[1] = (uint32_t)-5;
    arm_exec_vfp(&c, 0xEEB80AE0u, 8);  CHECK(c.vfp.s[0] == -5.0f);          // vcvt.f32.s32
    c.vfp.u32[1] = 0xFFFFFFFFu;
    arm_exec_vfp(&c, 0xEEB80A60u, 8);  CHECK(c.vfp.s[0] == 4294967296.0f);  // vcvt.f32.u32
    c.vfp.s[1] = 1.5f;
    arm_exec_vfp(&c, 0xEEB70AE0u, 8);  CHECK(c.vfp.d[0] == 1.5);            // vcvt.f64.f32 d0,s1
    c.vfp.d[1] = 1e40;
    arm_exec_vfp(&c, 0xEEB70BC1u, 8);  CHECK(std::isinf(c.vfp.s[0]));       // vcvt.f32.f64 s0,d1
}
TEST_CASE("vcvt_fixed") {
    CPUContext c = mk(); c.vfp.s[0] = 1.5f;
    arm_exec_vfp(&c, 0xEEBE0ACCu, 8);                // vcvt.s32.f32 s0,s0,#8
    CHECK(c.vfp.u32[0] == 384u);
    arm_exec_vfp(&c, 0xEEBA0ACCu, 8);                // vcvt.f32.s32 s0,s0,#8
    CHECK(c.vfp.s[0] == 1.5f);
    c.vfp.s[0] = -1.5f;
    arm_exec_vfp(&c, 0xEEBE0ACCu, 8);
    CHECK((int32_t)c.vfp.u32[0] == -384);
}
TEST_CASE("vfp_rounding_mode_arith") {
    FpGuard g;
    CPUContext c = mk(); c.vfp.s[1] = 1.0f; c.vfp.s[2] = 3.0f;
    SYNC(c);
    vx(&c, 0xEE800A81u);  CHECK(c.vfp.u32[0] == 0x3EAAAAABu);  // RN
    c.fpscr = 3u << 22; SYNC(c);
    vx(&c, 0xEE800A81u);  CHECK(c.vfp.u32[0] == 0x3EAAAAAAu);  // RZ
    c.fpscr = 2u << 22; SYNC(c);
    vx(&c, 0xEE800A81u);  CHECK(c.vfp.u32[0] == 0x3EAAAAAAu);  // RM
    c.fpscr = 1u << 22; SYNC(c);
    vx(&c, 0xEE800A81u);  CHECK(c.vfp.u32[0] == 0x3EAAAAABu);  // RP
}
TEST_CASE("vadd_rz_vs_rn_last_bit") {
    FpGuard g;
    CPUContext c = mk(); c.vfp.s[1] = 1.0f; c.vfp.u32[2] = 0x33C00000;       // 1.5 * 2^-24
    SYNC(c);
    vx(&c, 0xEE300A81u);  CHECK(c.vfp.u32[0] == 0x3F800001u);  // RN rounds up
    c.fpscr = 3u << 22; SYNC(c);
    vx(&c, 0xEE300A81u);  CHECK(c.vfp.u32[0] == 0x3F800000u);  // RZ truncates
}
TEST_CASE("vmsr_mirrors_fpscr_into_host_mxcsr") {
    FpGuard g;
    CPUContext c = mk(); c.r[0] = (3u << 22) | (1u << 24);
    arm_exec_vfp(&c, 0xEEE10A10u, 8);                // vmsr fpscr,r0
    unsigned csr = _mm_getcsr();
    CHECK(((csr >> 13) & 3u) == 3u);                 // RZ
    CHECK((csr & 0x8040u) == 0x8040u);               // FTZ | DAZ
    CHECK((csr & 0x1F80u) == 0x1F80u);               // exceptions masked
}
TEST_CASE("vfp_flush_to_zero") {
    FpGuard g;
    CPUContext c = mk(); c.vfp.u32[1] = 0x00400000; c.vfp.s[2] = 2.0f;      // denormal * 2
    SYNC(c);
    vx(&c, 0xEE200A81u);  CHECK(c.vfp.u32[0] == 0x00800000u);
    c.fpscr = 1u << 24; SYNC(c);
    vx(&c, 0xEE200A81u);  CHECK(c.vfp.u32[0] == 0u);           // input flushed
    c.vfp.u32[1] = 0x00800000; c.vfp.s[2] = 0.5f;
    vx(&c, 0xEE200A81u);  CHECK(c.vfp.u32[0] == 0u);           // output flushed (denormal result -> 0)
    c.fpscr = 0; SYNC(c);
    vx(&c, 0xEE200A81u);  CHECK(c.vfp.u32[0] == 0x00400000u);
}
TEST_CASE("vfp_nan_handling") {
    CPUContext c = mk(); c.vfp.u32[1] = 0x7FC12345; c.vfp.s[2] = 1.0f;
    arm_exec_vfp(&c, 0xEE300A81u, 8);  CHECK(c.vfp.u32[0] == 0x7FC12345u);  // propagate
    c.vfp.u32[1] = 0x7F800001;                                               // signalling
    arm_exec_vfp(&c, 0xEE300A81u, 8);  CHECK(c.vfp.u32[0] == 0x7FC00001u);
    c.fpscr = 1u << 25;                                                      // DN
    c.vfp.u32[1] = 0x7FC12345;
    arm_exec_vfp(&c, 0xEE300A81u, 8);  CHECK(c.vfp.u32[0] == 0x7FC00000u);
    c.fpscr = 0; c.vfp.u32[1] = 0x7F800000; c.vfp.u32[2] = 0x7F800000;       // inf - inf
    arm_exec_vfp(&c, 0xEE300AC1u, 8);  CHECK(c.vfp.u32[0] == 0x7FC00000u);
    c.fpscr = 1u << 25; c.vfp.u32[1] = 0xFFC12345;                           // DN: any NaN result
    arm_exec_vfp(&c, 0xEE200A81u, 8);  CHECK(c.vfp.u32[0] == 0x7FC00000u);
    c.vfp.u64[1] = 0xFFF8123400000001ull; c.vfp.d[2] = 1.0;                  // f64, DN
    arm_exec_vfp(&c, 0xEE310B02u, 8);  CHECK(c.vfp.u64[0] == 0x7FF8000000000000ull);
}
TEST_CASE("vmov_core_transfers") {
    CPUContext c = mk(); c.r[1] = 0x3F800000;
    arm_exec_vfp(&c, 0xEE001A10u, 8);                // vmov s0,r1
    CHECK(c.vfp.u32[0] == 0x3F800000u);
    c.vfp.u32[0] = 0x12345678;
    arm_exec_vfp(&c, 0xEE101A10u, 8);                // vmov r1,s0
    CHECK(c.r[1] == 0x12345678u);
    c.vfp.u64[0] = 0x1111222233334444ull;
    arm_exec_vfp(&c, 0xEC510B10u, 8);                // vmov r0,r1,d0
    CHECK(c.r[0] == 0x33334444u); CHECK(c.r[1] == 0x11112222u);
    c.r[0] = 0xAAAAAAAAu; c.r[1] = 0xBBBBBBBBu;
    arm_exec_vfp(&c, 0xEC410B10u, 8);                // vmov d0,r0,r1
    CHECK(c.vfp.u64[0] == 0xBBBBBBBBAAAAAAAAull);
    c.r[0] = 7;
    arm_exec_vfp(&c, 0xEE200B10u, 8);                // vmov.32 d0[1],r0
    CHECK(c.vfp.u32[1] == 7u);
    c.vfp.u32[3] = 99;
    arm_exec_vfp(&c, 0xEE310B10u, 8);                // vmov.32 r0,d1[1]
    CHECK(c.r[0] == 99u);
}
TEST_CASE("vldr_vstr") {
    ensure_mem();
    CPUContext c = mk(); c.r[1] = 0x08000300;
    MEM_WRITE32(0x08000304, bf(1.5f)); MEM_WRITE64(0x08000310, bd(2.5));
    arm_exec_vfp(&c, 0xED910A01u, 8);                // vldr s0,[r1,#4]
    CHECK(c.vfp.s[0] == 1.5f);
    c.r[1] = 0x08000310;
    arm_exec_vfp(&c, 0xED910B00u, 8);                // vldr d0,[r1]
    CHECK(c.vfp.d[0] == 2.5);
    c.r[1] = 0x08000300;
    c.vfp.s[0] = 8.0f;
    arm_exec_vfp(&c, 0xED810A01u, 8);                // vstr s0,[r1,#4]
    CHECK(MEM_READ32(0x08000304) == bf(8.0f));
    MEM_WRITE32(0x08000108, bf(4.0f));
    arm_exec_vfp(&c, 0xED9F0A00u, 0x0800010Au);      // vldr s0,[pc] with pc=..0A -> aligned ..08
    CHECK(c.vfp.s[0] == 4.0f);
}
TEST_CASE("vldm_vstm_vpush_vpop") {
    ensure_mem();
    CPUContext c = mk(); c.r[13] = 0x08001000;
    for (int i = 0; i < 4; i++) c.vfp.u32[i] = 0x100 + i;
    arm_exec_vfp(&c, 0xED2D0A04u, 8);                // vpush {s0-s3}
    CHECK(c.r[13] == 0x08000FF0u);
    CHECK(MEM_READ32(0x08000FF0) == 0x100u); CHECK(MEM_READ32(0x08000FFC) == 0x103u);
    for (int i = 0; i < 4; i++) c.vfp.u32[i] = 0;
    arm_exec_vfp(&c, 0xECBD0A04u, 8);                // vpop {s0-s3}
    CHECK(c.r[13] == 0x08001000u);
    CHECK(c.vfp.u32[0] == 0x100u); CHECK(c.vfp.u32[3] == 0x103u);
    c.r[1] = 0x08000400;
    MEM_WRITE64(0x08000400, 0x1122334455667788ull); MEM_WRITE64(0x08000408, 0x99AABBCCDDEEFF00ull);
    arm_exec_vfp(&c, 0xECB10B04u, 8);                // vldmia r1!,{d0,d1}
    CHECK(c.vfp.u64[0] == 0x1122334455667788ull); CHECK(c.vfp.u64[1] == 0x99AABBCCDDEEFF00ull);
    CHECK(c.r[1] == 0x08000410u);
    c.r[1] = 0x08000500; c.vfp.u32[0] = 0xA; c.vfp.u32[1] = 0xB;
    arm_exec_vfp(&c, 0xEC810A02u, 8);                // vstmia r1,{s0,s1}
    CHECK(MEM_READ32(0x08000500) == 0xAu); CHECK(MEM_READ32(0x08000504) == 0xBu);
    CHECK(c.r[1] == 0x08000500u);
}

// ---------------------------------------------------------------- dispatch (arm_exec_normal)
TEST_CASE("normal_dispatch_each_class") {
    ensure_mem();
    CPUContext c = mk();
    c.r[1] = 0x7FFFFFFF; c.r[2] = 1;
    arm_exec_normal(&c, 0xE0910002u, 8);             // adds r0,r1,r2 (dataproc)
    CHECK(c.r[0] == 0x80000000u); CHECK(c.v == 1);
    c.r[1] = 6; c.r[2] = 7;
    arm_exec_normal(&c, 0xE0000291u, 8);             // mul r0,r1,r2
    CHECK(c.r[0] == 42u);
    c.r[1] = 0x08000600; MEM_WRITE32(0x08000604, 0xCAFE);
    arm_exec_normal(&c, 0xE5910004u, 8);             // ldr r0,[r1,#4]
    CHECK(c.r[0] == 0xCAFEu);
    MEM_WRITE32(0x08000600, 11); MEM_WRITE32(0x08000604, 12);
    c.r[1] = 0x08000600;
    arm_exec_normal(&c, 0xE8910006u, 8);             // ldm r1,{r1,r2}
    CHECK(c.r[1] == 11u); CHECK(c.r[2] == 12u);
    c.r[1] = 0x00010000;
    arm_exec_normal(&c, 0xE16F0F11u, 8);             // clz r0,r1
    CHECK(c.r[0] == 15u);
    c.r[1] = 0x11223344;
    arm_exec_normal(&c, 0xE6BF0F31u, 8);             // rev (media)
    CHECK(c.r[0] == 0x44332211u);
    c.r[1] = 0x7FFFFFFF; c.r[2] = 1;
    arm_exec_normal(&c, 0xE1020051u, 8);             // qadd (misc space -> media)
    CHECK(c.r[0] == 0x7FFFFFFFu); CHECK(c.q == 1);
    c.r[1] = 0x08000700; c.r[2] = 9; MEM_WRITE32(0x08000700, 5);
    arm_exec_normal(&c, 0xE1910F9Fu, 8);             // ldrex
    arm_exec_normal(&c, 0xE1813F92u, 8);             // strex
    CHECK(c.r[3] == 0u); CHECK(MEM_READ32(0x08000700) == 9u);
    c.tls = 0x1FF82000;
    arm_exec_normal(&c, 0xEE1D0F70u, 8);             // mrc tls
    CHECK(c.r[0] == 0x1FF82000u);
    c.vfp.s[1] = 1.5f; c.vfp.s[2] = 2.25f;
    arm_exec_normal(&c, 0xEE300A81u, 8);             // vadd.f32
    CHECK(c.vfp.s[0] == 3.75f);
    c.r[1] = 0x08000800; MEM_WRITE32(0x08000804, bf(8.5f));
    arm_exec_normal(&c, 0xED910A01u, 8);             // vldr
    CHECK(c.vfp.s[0] == 8.5f);
}
TEST_CASE("normal_hint_and_cond_space") {
    ensure_mem();
    CPUContext c = mk(); c.r[1] = 0x08000900;
    CPUContext d = c;
    arm_exec_normal(&c, 0xF5D1F000u, 8);             // pld [r1]
    arm_exec_normal(&c, 0xF7D1F002u, 8);             // pld [r1,r2]
    arm_exec_normal(&c, 0xE320F000u, 8);             // nop
    CHECK(std::memcmp(&c, &d, sizeof c) == 0);
    c.excl_valid = 1; c.excl_addr = 0x1234;
    arm_exec_normal(&c, 0xF57FF01Fu, 8);             // clrex
    CHECK(c.excl_valid == 0);
}
