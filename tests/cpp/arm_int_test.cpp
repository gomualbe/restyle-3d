#include "doctest/doctest.h"
#include <cstring>
#include "fabstyle/arm_exec.h"
#include "runtime/memory.hpp"

static void ensure_mem() {
    static bool ok = fab::mem_init();
    REQUIRE(ok);
    REQUIRE(fab::mem_map(0x08000000, 0x2000, true));
}
static CPUContext mk() { CPUContext c; std::memset(&c, 0, sizeof c); return c; }
#define FLAGS(c, N, Z, C, V) CHECK((c).n == (N)); CHECK((c).z == (Z)); CHECK((c).c == (C)); CHECK((c).v == (V))

TEST_CASE("cond_table") {
    for (uint32_t f = 0; f < 16; f++) {
        CPUContext c = mk();
        c.n = (f >> 3) & 1; c.z = (f >> 2) & 1; c.c = (f >> 1) & 1; c.v = f & 1;
        int exp[16] = {
            (int)c.z, (int)!c.z, (int)c.c, (int)!c.c, (int)c.n, (int)!c.n, (int)c.v, (int)!c.v,
            (int)(c.c && !c.z), (int)(!c.c || c.z), (int)(c.n == c.v), (int)(c.n != c.v),
            (int)(!c.z && c.n == c.v), (int)(c.z || c.n != c.v), 1, 1};
        for (uint32_t k = 0; k < 16; k++) CHECK(arm_cond_pass(&c, k) == exp[k]);
    }
    CPUContext c = mk(); c.z = 1; c.c = 1;      // explicit spot checks
    CHECK(arm_cond_pass(&c, 0) == 1);  CHECK(arm_cond_pass(&c, 8) == 0);
    CHECK(arm_cond_pass(&c, 9) == 1);  CHECK(arm_cond_pass(&c, 13) == 1);
    CHECK(arm_cond_pass(&c, 15) == 1);
}

TEST_CASE("adds_overflow") {
    CPUContext c = mk(); c.r[1] = 0x7FFFFFFF; c.r[2] = 1;
    arm_exec_dataproc(&c, 0xE0910002u, 0);   // adds r0,r1,r2
    CHECK(c.r[0] == 0x80000000u); FLAGS(c, 1, 0, 0, 1);
}
TEST_CASE("subs_borrow") {
    CPUContext c = mk(); c.r[1] = 0; c.r[2] = 1;
    arm_exec_dataproc(&c, 0xE0510002u, 0);   // subs r0,r1,r2
    CHECK(c.r[0] == 0xFFFFFFFFu); FLAGS(c, 1, 0, 0, 0);
    c.r[1] = 5; c.r[2] = 5;
    arm_exec_dataproc(&c, 0xE0510002u, 0);
    CHECK(c.r[0] == 0); FLAGS(c, 0, 1, 1, 0);   // no borrow -> C=1
}
TEST_CASE("movs_lsl_carry") {
    CPUContext c = mk(); c.r[1] = 0x80000001u;
    arm_exec_dataproc(&c, 0xE1B00081u, 0);   // movs r0,r1,lsl #1
    CHECK(c.r[0] == 2); CHECK(c.c == 1);
}
TEST_CASE("lsl0_keeps_carry") {
    CPUContext c = mk(); c.r[1] = 0x80000000u; c.c = 1;
    arm_exec_dataproc(&c, 0xE1B00001u, 0);   // movs r0,r1
    CHECK(c.r[0] == 0x80000000u); CHECK(c.c == 1); CHECK(c.n == 1);
    c.c = 0;
    arm_exec_dataproc(&c, 0xE1B00001u, 0);
    CHECK(c.c == 0);
}
TEST_CASE("rrx") {
    CPUContext c = mk(); c.r[1] = 3; c.c = 1;
    arm_exec_dataproc(&c, 0xE1B00061u, 0);   // rrxs r0,r1
    CHECK(c.r[0] == 0x80000001u); CHECK(c.c == 1);
}
TEST_CASE("lsr_asr_32") {
    CPUContext c = mk(); c.r[1] = 0x80000000u;
    arm_exec_dataproc(&c, 0xE1B00021u, 0);   // lsrs r0,r1,#32
    CHECK(c.r[0] == 0); CHECK(c.c == 1); CHECK(c.z == 1);
    arm_exec_dataproc(&c, 0xE1B00041u, 0);   // asrs r0,r1,#32
    CHECK(c.r[0] == 0xFFFFFFFFu); CHECK(c.c == 1); CHECK(c.n == 1);
}
TEST_CASE("reg_shift_ge32") {
    CPUContext c = mk(); c.r[1] = 0x80000001u; c.r[2] = 32;
    arm_exec_dataproc(&c, 0xE1B00231u, 0);   // lsrs r0,r1,r2
    CHECK(c.r[0] == 0); CHECK(c.c == 1);
    c.r[2] = 33;
    arm_exec_dataproc(&c, 0xE1B00231u, 0);
    CHECK(c.r[0] == 0); CHECK(c.c == 0);
    c.r[2] = 0; c.c = 1; c.r[1] = 7;
    arm_exec_dataproc(&c, 0xE1B00231u, 0);   // amount 0: value and carry unchanged
    CHECK(c.r[0] == 7); CHECK(c.c == 1);
}
TEST_CASE("rotated_imm_carry") {
    CPUContext c = mk();
    arm_exec_dataproc(&c, 0xE3B00102u, 0);   // movs r0,#0x80000000
    CHECK(c.r[0] == 0x80000000u); CHECK(c.c == 1);
    c.c = 1;
    arm_exec_dataproc(&c, 0xE3B00001u, 0);   // movs r0,#1 : rotate 0 keeps C
    CHECK(c.c == 1);
}
TEST_CASE("adc_sbc_carry") {
    CPUContext c = mk(); c.r[3] = 10; c.r[2] = 3; c.c = 1;
    arm_exec_dataproc(&c, 0xE0A30002u, 0);   // adc r0,r3,r2
    CHECK(c.r[0] == 14);
    c.c = 0;
    arm_exec_dataproc(&c, 0xE0C30002u, 0);   // sbc r0,r3,r2 : 10-3-1
    CHECK(c.r[0] == 6);
    c.c = 1;
    arm_exec_dataproc(&c, 0xE0C30002u, 0);
    CHECK(c.r[0] == 7);
}
TEST_CASE("pc_operand_and_rd15") {
    CPUContext c = mk();
    arm_exec_dataproc(&c, 0xE28F0004u, 0x1008);   // add r0,pc,#4
    CHECK(c.r[0] == 0x100C);
    c.r[14] = 0x2000;
    arm_exec_dataproc(&c, 0xE1A0F00Eu, 0x1008);   // mov pc,lr
    CHECK(c.r[15] == 0x2000);
}
TEST_CASE("cmp_tst_no_writeback") {
    CPUContext c = mk(); c.r[0] = 5; c.r[1] = 5;
    arm_exec_dataproc(&c, 0xE1500001u, 0);   // cmp r0,r1
    CHECK(c.z == 1); CHECK(c.c == 1); CHECK(c.r[0] == 5);
}

TEST_CASE("ldr_imm") {
    ensure_mem();
    MEM_WRITE32(0x08000004, 0xCAFEBABEu);
    CPUContext c = mk(); c.r[1] = 0x08000000;
    arm_exec_ldst(&c, 0xE5910004u, 0);       // ldr r0,[r1,#4]
    CHECK(c.r[0] == 0xCAFEBABEu);
}
TEST_CASE("str_pre_wb") {
    ensure_mem();
    CPUContext c = mk(); c.r[1] = 0x08000104; c.r[0] = 0x12345678;
    arm_exec_ldst(&c, 0xE5210004u, 0);       // str r0,[r1,#-4]!
    CHECK(c.r[1] == 0x08000100); CHECK(MEM_READ32(0x08000100) == 0x12345678u);
}
TEST_CASE("ldr_unaligned_plain") {
    ensure_mem();
    MEM_WRITE32(0x08000200, 0x44332211u); MEM_WRITE32(0x08000204, 0x88776655u);
    CPUContext c = mk(); c.r[1] = 0x08000201;
    arm_exec_ldst(&c, 0xE5910000u, 0);       // ldr r0,[r1]
    CHECK(c.r[0] == 0x55443322u);
}
TEST_CASE("ldr_pc_and_post_index") {
    ensure_mem();
    MEM_WRITE32(0x08000300, 0x00001234u);
    CPUContext c = mk(); c.r[1] = 0x08000300;
    arm_exec_ldst(&c, 0xE491F004u, 0);       // ldr pc,[r1],#4
    CHECK(c.r[15] == 0x1234u); CHECK(c.r[1] == 0x08000304);
}
TEST_CASE("str_pc_stores_pc") {
    ensure_mem();
    CPUContext c = mk(); c.r[1] = 0x08000310;
    arm_exec_ldst(&c, 0xE581F000u, 0x5008);  // str pc,[r1]
    CHECK(MEM_READ32(0x08000310) == 0x5008u);
}
TEST_CASE("ldr_reg_offset_shifted") {
    ensure_mem();
    MEM_WRITE32(0x08000408, 0xAABBCCDDu);
    CPUContext c = mk(); c.r[1] = 0x08000400; c.r[2] = 2;
    arm_exec_ldst(&c, 0xE7910102u, 0);       // ldr r0,[r1,r2,lsl #2]
    CHECK(c.r[0] == 0xAABBCCDDu);
}
TEST_CASE("halfword_and_signed") {
    ensure_mem();
    MEM_WRITE32(0x08000500, 0x8180FF7Fu);
    CPUContext c = mk(); c.r[1] = 0x08000500;
    arm_exec_ldst(&c, 0xE1D100B2u, 0);       // ldrh r0,[r1,#2]
    CHECK(c.r[0] == 0x8180u);
    arm_exec_ldst(&c, 0xE1D100D2u, 0);       // ldrsb r0,[r1,#2]
    CHECK(c.r[0] == 0xFFFFFF80u);
    arm_exec_ldst(&c, 0xE1D100F2u, 0);       // ldrsh r0,[r1,#2]
    CHECK(c.r[0] == 0xFFFF8180u);
    c.r[0] = 0xBEEF1234u;
    arm_exec_ldst(&c, 0xE1C100B0u, 0);       // strh r0,[r1]
    CHECK(MEM_READ32(0x08000500) == 0x81801234u);
}
TEST_CASE("ldrd_strd") {
    ensure_mem();
    CPUContext c = mk(); c.r[1] = 0x08000600; c.r[2] = 0x11111111; c.r[3] = 0x22222222;
    arm_exec_ldst(&c, 0xE1C120F0u, 0);       // strd r2,r3,[r1]
    CHECK(MEM_READ32(0x08000604) == 0x22222222u);
    c.r[0] = 0x08000600;
    arm_exec_ldst(&c, 0xE1C040D0u, 0);       // ldrd r4,r5,[r0]
    CHECK(c.r[4] == 0x11111111u); CHECK(c.r[5] == 0x22222222u);
}

TEST_CASE("ldm_stm_modes") {
    ensure_mem();
    CPUContext c = mk(); c.r[0] = 0x08000700; c.r[1] = 0xA; c.r[2] = 0xB;
    arm_exec_ldstm(&c, 0xE8A00006u, 0);      // stmia r0!,{r1,r2}
    CHECK(MEM_READ32(0x08000700) == 0xA); CHECK(MEM_READ32(0x08000704) == 0xB);
    CHECK(c.r[0] == 0x08000708);
    c.r[0] = 0x08000708;
    arm_exec_ldstm(&c, 0xE9200006u, 0);      // stmdb r0!,{r1,r2}
    CHECK(c.r[0] == 0x08000700); CHECK(MEM_READ32(0x08000700) == 0xA);
    c.r[0] = 0x08000700; c.r[1] = c.r[2] = 0;
    arm_exec_ldstm(&c, 0xE9900006u, 0);      // ldmib r0,{r1,r2}
    CHECK(c.r[1] == 0xB);                    // from 0x704
    c.r[0] = 0x08000704;
    arm_exec_ldstm(&c, 0xE8100006u, 0);      // ldmda r0,{r1,r2}
    CHECK(c.r[1] == 0xA); CHECK(c.r[2] == 0xB);
}
TEST_CASE("ldm_wb_base_in_list_loaded_wins") {
    ensure_mem();
    MEM_WRITE32(0x08000800, 0x77); MEM_WRITE32(0x08000804, 0x88);
    CPUContext c = mk(); c.r[1] = 0x08000800;
    arm_exec_ldstm(&c, 0xE8B10006u, 0);      // ldm r1!,{r1,r2}
    CHECK(c.r[1] == 0x77); CHECK(c.r[2] == 0x88);
    c.r[1] = 0x08000800; c.r[3] = 0;
    arm_exec_ldstm(&c, 0xE8B1000Cu, 0);      // ldm r1!,{r2,r3}
    CHECK(c.r[1] == 0x08000808);
}
TEST_CASE("ldm_pop_pc") {
    ensure_mem();
    MEM_WRITE32(0x08000900, 0x31); MEM_WRITE32(0x08000904, 0x4000);
    CPUContext c = mk(); c.r[13] = 0x08000900;
    arm_exec_ldstm(&c, 0xE8BD8002u, 0);      // pop {r1,pc}
    CHECK(c.r[1] == 0x31); CHECK(c.r[15] == 0x4000); CHECK(c.r[13] == 0x08000908);
}
TEST_CASE("stm_pc_stores_pc") {
    ensure_mem();
    CPUContext c = mk(); c.r[13] = 0x08000A08;
    arm_exec_ldstm(&c, 0xE92D8000u, 0x7008); // push {pc}
    CHECK(MEM_READ32(0x08000A04) == 0x7008u); CHECK(c.r[13] == 0x08000A04);
}

TEST_CASE("umull") {
    CPUContext c = mk(); c.r[2] = c.r[3] = 0xFFFFFFFFu;
    arm_exec_multiply(&c, 0xE0810392u, 0);   // umull r0,r1,r2,r3
    CHECK(c.r[0] == 1); CHECK(c.r[1] == 0xFFFFFFFEu);
}
TEST_CASE("mul_mla_flags") {
    CPUContext c = mk(); c.r[1] = 3; c.r[2] = 0x80000000u; c.r[3] = 5; c.c = 1; c.v = 1;
    arm_exec_multiply(&c, 0xE0100291u, 0);   // muls r0,r1,r2
    CHECK(c.r[0] == 0x80000000u); CHECK(c.n == 1); CHECK(c.z == 0); CHECK(c.c == 1); CHECK(c.v == 1);
    arm_exec_multiply(&c, 0xE0203291u, 0);   // mla r0,r1,r2,r3
    CHECK(c.r[0] == 0x80000005u);
}
TEST_CASE("smull_smlal_umaal") {
    CPUContext c = mk(); c.r[2] = 0xFFFFFFFFu; c.r[3] = 2;     // -1 * 2
    arm_exec_multiply(&c, 0xE0C10392u, 0);   // smull r0,r1,r2,r3
    CHECK(c.r[0] == 0xFFFFFFFEu); CHECK(c.r[1] == 0xFFFFFFFFu);
    c.r[0] = 5; c.r[1] = 0;
    arm_exec_multiply(&c, 0xE0E10392u, 0);   // smlal r0,r1,r2,r3
    CHECK(c.r[0] == 3); CHECK(c.r[1] == 0);
    c.r[2] = c.r[3] = 0xFFFFFFFFu; c.r[0] = 1; c.r[1] = 2;
    arm_exec_multiply(&c, 0xE0410392u, 0);   // umaal r0,r1,r2,r3
    // 0xFFFFFFFE00000001 + 1 + 2
    CHECK(c.r[0] == 4); CHECK(c.r[1] == 0xFFFFFFFEu);
}
TEST_CASE("smlal_flags_ns") {
    CPUContext c = mk(); c.r[2] = 0xFFFFFFFFu; c.r[3] = 1; c.c = 1;
    arm_exec_multiply(&c, 0xE0D10392u, 0);   // smulls r0,r1,r2,r3
    CHECK(c.n == 1); CHECK(c.z == 0); CHECK(c.c == 1);
}
TEST_CASE("halfword_multiplies") {
    CPUContext c = mk(); c.r[1] = 0x0003FFFEu; c.r[2] = 0x00050004u;   // r1: top 3, bot -2; r2: top 5, bot 4
    arm_exec_multiply(&c, 0xE1600281u, 0);   // smulbb r0,r1,r2
    CHECK(c.r[0] == 0xFFFFFFF8u);
    arm_exec_multiply(&c, 0xE16002E1u, 0);   // smultt r0,r1,r2
    CHECK(c.r[0] == 15);
    c.r[3] = 100;
    arm_exec_multiply(&c, 0xE1003281u, 0);   // smlabb r0,r1,r2,r3
    CHECK(c.r[0] == 92); CHECK(c.q == 0);
    c.r[1] = 0x00007FFFu; c.r[2] = 0x00007FFFu; c.r[3] = 0x7FFFFFFFu;
    arm_exec_multiply(&c, 0xE1003281u, 0);
    CHECK(c.q == 1); CHECK(c.r[0] == 0xBFFF0000u);
}
TEST_CASE("smulw_smlaw_smlal_xy") {
    CPUContext c = mk(); c.r[1] = 0x00010000u; c.r[2] = 0x00000006u;   // Rn=r1, Rm(11:8)=r2
    arm_exec_multiply(&c, 0xE12002A1u, 0);   // smulwb r0,r1,r2 : (65536*6)>>16
    CHECK(c.r[0] == 6);
    c.r[3] = 10;
    arm_exec_multiply(&c, 0xE1203281u, 0);   // smlawb r0,r1,r2,r3
    CHECK(c.r[0] == 16);
    c.r[4] = 1; c.r[5] = 0; c.r[1] = 0xFFFFFFFFu; c.r[2] = 3;
    arm_exec_multiply(&c, 0xE1454281u, 0);   // smlalbb r4,r5,r1,r2 : -1*3 + 1 = -2
    CHECK(c.r[4] == 0xFFFFFFFEu); CHECK(c.r[5] == 0xFFFFFFFFu);
}

TEST_CASE("clz") {
    CPUContext c = mk(); c.r[1] = 0x00010000u;
    arm_exec_misc(&c, 0xE16F0F11u, 0);
    CHECK(c.r[0] == 15);
    c.r[1] = 0; arm_exec_misc(&c, 0xE16F0F11u, 0);
    CHECK(c.r[0] == 32);
}
TEST_CASE("swp_swpb") {
    ensure_mem();
    MEM_WRITE32(0x08000B00, 0x11223344u);
    CPUContext c = mk(); c.r[1] = 0xAA; c.r[2] = 0x08000B01;   // misaligned: word aligned
    arm_exec_misc(&c, 0xE1020091u, 0);       // swp r0,r1,[r2]
    CHECK(c.r[0] == 0x11223344u); CHECK(MEM_READ32(0x08000B00) == 0xAA);
    c.r[1] = 0xBB;
    arm_exec_misc(&c, 0xE1420091u, 0);       // swpb r0,r1,[r2]
    CHECK(c.r[0] == 0); CHECK(MEM_READ8(0x08000B01) == 0xBB);
}
TEST_CASE("mrs_msr") {
    CPUContext c = mk(); c.n = 1; c.c = 1; c.q = 1; c.ge = 0x5;
    arm_exec_misc(&c, 0xE10F0000u, 0);       // mrs r0,apsr
    CHECK((c.r[0] & 0xFF0F0000u) == 0xA8050000u);
    CPUContext d = mk(); d.r[1] = 0x50000000u;
    arm_exec_misc(&d, 0xE128F001u, 0);       // msr apsr_nzcvq,r1
    CHECK(d.n == 0); CHECK(d.z == 1); CHECK(d.c == 0); CHECK(d.v == 1);
    d.r[1] = 0x000A0000u;
    arm_exec_misc(&d, 0xE124F001u, 0);       // msr apsr_s,r1
    CHECK(d.ge == 0xA); CHECK(d.z == 1);
}
