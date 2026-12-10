// Differential test: generated C (func_XXXXXXXX) vs the ARM interpreter (interp_run) on the
// synthetic fixture image in tests/recomp_fixtures. Both paths start from the same random
// register/flag/VFP state and the same scratch memory; all results must match bit-for-bit.
#include "doctest/doctest.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "fabstyle/arm_exec_vfp.h"
#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"
#include "fabstyle/mem.h"
#include "runtime/interpreter.hpp"
#include "runtime/memory.hpp"

extern "C" {
extern const uint32_t g_fixture_base;
extern const uint8_t g_fixture_text[];
extern const size_t g_fixture_text_size;
extern const uint32_t g_fixture_starts[];
extern const size_t g_fixture_count;
extern const uint32_t g_fixture_fz_denorm;
}

// svc_dispatch stub shared by both paths: deterministic, so a mismatch means a real divergence.
extern "C" void svc_dispatch(CPUContext* c, uint32_t imm, uint32_t pc) { c->r[0] += imm + pc; }

namespace {

const uint32_t kStop = 0x00F00000u;          // not mapped; both runs return when reaching it
const uint32_t kScratch = 0x08000000u;
const uint32_t kScratchSize = 0x2000u;
const uint32_t kStackTop = kScratch + 0x1000u;
const uint32_t kSeeds = 200;

struct Rng {
    uint64_t s;
    uint32_t next() {
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        return static_cast<uint32_t>(s);
    }
};

struct State {
    CPUContext ctx;
    std::vector<uint32_t> scratch;
};

State make_state(Rng& g) {
    State st;
    std::memset(&st.ctx, 0, sizeof st.ctx);
    for (int i = 0; i < 13; ++i) st.ctx.r[i] = g.next();
    st.ctx.r[13] = kStackTop;
    st.ctx.r[14] = kStop;
    st.ctx.n = g.next() & 1u;
    st.ctx.z = g.next() & 1u;
    st.ctx.c = g.next() & 1u;
    st.ctx.v = g.next() & 1u;
    st.ctx.q = g.next() & 1u;
    st.ctx.ge = g.next() & 0xFu;
    st.ctx.fpscr = 0x01000000u | (g.next() & 0x00C00000u);  // FZ=1, random rounding mode
    for (int i = 0; i < 32; ++i)
        st.ctx.vfp.s[i] = static_cast<float>(static_cast<int>(g.next() % 2001u) - 1000) / 7.0f;
    st.scratch.resize(kScratchSize / 4);
    for (auto& w : st.scratch) w = g.next();
    return st;
}

void load_scratch(const std::vector<uint32_t>& words) {
    for (uint32_t i = 0; i < words.size(); ++i) MEM_WRITE32(kScratch + 4 * i, words[i]);
}

std::vector<uint32_t> read_scratch() {
    std::vector<uint32_t> out(kScratchSize / 4);
    for (uint32_t i = 0; i < out.size(); ++i) out[i] = MEM_READ32(kScratch + 4 * i);
    return out;
}

// Returns a description of the first difference, or "" when the states agree.
std::string diff(const CPUContext& a, const CPUContext& b, const std::vector<uint32_t>& ma,
                 const std::vector<uint32_t>& mb) {
    char buf[160];
    for (int i = 0; i < 15; ++i) {
        if (a.r[i] != b.r[i]) {
            std::snprintf(buf, sizeof buf, "r%d gen=%08X interp=%08X", i, a.r[i], b.r[i]);
            return buf;
        }
    }
    if (a.n != b.n || a.z != b.z || a.c != b.c || a.v != b.v || a.q != b.q || a.ge != b.ge)
        return "flags differ";
    for (int i = 0; i < 32; ++i) {
        if (a.vfp.u32[i] != b.vfp.u32[i]) {
            std::snprintf(buf, sizeof buf, "s%d gen=%08X interp=%08X", i, a.vfp.u32[i],
                          b.vfp.u32[i]);
            return buf;
        }
    }
    for (size_t i = 0; i < ma.size(); ++i) {
        if (ma[i] != mb[i]) {
            std::snprintf(buf, sizeof buf, "mem+%zu gen=%08X interp=%08X", i * 4, ma[i], mb[i]);
            return buf;
        }
    }
    return "";
}

}  // namespace

TEST_CASE("all_fixtures_match") {
    static bool ok = fab::mem_init();
    REQUIRE(ok);
    REQUIRE(fab::mem_map(g_fixture_base, 0x2000, true));
    REQUIRE(fab::mem_map(kScratch, kScratchSize, true));
    for (size_t i = 0; i < g_fixture_text_size; ++i)
        MEM_WRITE8(g_fixture_base + i, g_fixture_text[i]);

    int mismatches = 0;
    bool fz_seen = false;
    for (size_t f = 0; f < g_fixture_count; ++f) {
        const uint32_t start = g_fixture_starts[f];
        GuestFunc fn = lookup_func(start);
        REQUIRE(fn != nullptr);
        Rng g{0x9E3779B97F4A7C15ull ^ (1234ull + start)};
        for (uint32_t seed = 0; seed < kSeeds; ++seed) {
            State st = make_state(g);
            State gen = st, interp = st;

            load_scratch(st.scratch);
            arm_fpenv_sync(&gen.ctx);   // guest-thread entry: host MXCSR mirrors FPSCR
            fn(&gen.ctx);
            std::vector<uint32_t> gen_mem = read_scratch();

            load_scratch(st.scratch);
            arm_fpenv_sync(&interp.ctx);
            fab::interp_run(&interp.ctx, start, kStop);
            std::vector<uint32_t> interp_mem = read_scratch();

            std::string d = diff(gen.ctx, interp.ctx, gen_mem, interp_mem);
            if (!d.empty()) {
                ++mismatches;
                if (mismatches <= 10)
                    std::fprintf(stderr, "MISMATCH fixture 0x%08X seed %u: %s\n", start, seed,
                                 d.c_str());
            }
            if (start == g_fixture_fz_denorm) {
                fz_seen = true;
                if (seed == 0)
                    CHECK(gen.ctx.vfp.u32[0] == 0u);  // denormal product flushed to zero (FZ=1)
            }
        }
    }
    REQUIRE(fz_seen);  // the FZ fixture must have run
    CHECK(mismatches == 0);
}
