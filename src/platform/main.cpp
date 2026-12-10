// Boot entry for the recompiled game. Usage:
//   fabstyle_<variant> [--assets <dir>] [--code <code.bin>] [--trace-calls]
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "fabstyle/arm_exec_vfp.h"
#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"
#include "runtime/loader.hpp"
#include "runtime/memory.hpp"

extern "C" int fab_trace_calls;  // set by dispatch.cpp when --trace-calls is given

namespace {

CPUContext g_ctx;
CPUContext* current_ctx() { return &g_ctx; }

bool read_file(const std::string& path, std::vector<uint8_t>& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

}  // namespace

int main(int argc, char** argv)
{
    std::string assets = "original_assets";
#ifdef FAB_CODE_FILE
    std::string code_path = FAB_CODE_FILE;   // variant-specific code image (e.g. the en build)
#else
    std::string code_path;                   // default: <assets>/exefs/code.bin
#endif
    bool trace = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--assets" && i + 1 < argc) assets = argv[++i];
        else if (a == "--code" && i + 1 < argc) code_path = argv[++i];
        else if (a == "--trace-calls") trace = true;
        else {
            std::fprintf(stderr, "usage: fabstyle [--assets <dir>] [--code <file>] [--trace-calls]\n");
            return 2;
        }
    }
    if (code_path.empty()) code_path = assets + "/exefs/code.bin";

    fab::ExHeaderInfo eh{};
    if (!fab::load_exheader(assets + "/exheader.json", eh)) {
        std::fprintf(stderr, "error: cannot read %s/exheader.json\n", assets.c_str());
        return 1;
    }
    std::vector<uint8_t> code;
    if (!read_file(code_path, code)) {
        std::fprintf(stderr, "error: cannot read %s\n", code_path.c_str());
        return 1;
    }
    if (!fab::mem_init()) return 1;
    fab::fault_install(current_ctx);
    fab::fault_set_func_table(g_func_table, g_func_count);
    if (!fab::load_code(code, eh, g_ctx)) {
        std::fprintf(stderr, "error: load_code failed\n");
        return 1;
    }

    g_ctx.fpscr = 0x03C00000u;               // 3DS default FPSCR
    arm_fpenv_sync(&g_ctx);
    fab_trace_calls = trace ? 1 : 0;

    GuestFunc entry = lookup_func(0x00100000u);
    if (!entry) {
        std::fprintf(stderr, "error: no function at the entry point 0x00100000\n");
        return 1;
    }
    entry(&g_ctx);
    return 0;
}
