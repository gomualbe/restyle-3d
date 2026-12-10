#include "doctest/doctest.h"
#include <windows.h>
#include <string>
#include <cstdio>
#include "fabstyle/mem.h"
#include "fabstyle/cpu_context.h"
#include "runtime/memory.hpp"

static void ensure_mem() {
    static bool ok = fab::mem_init();
    REQUIRE(ok);
}

TEST_CASE("map_read_write") {
    ensure_mem();
    REQUIRE(fab::mem_map(0x08000000, 0x2000, true));
    CHECK(fab::mem_is_mapped(0x08000000));
    MEM_WRITE32(0x08000FFE, 0x11223344u);
    CHECK(MEM_READ32(0x08000FFE) == 0x11223344u);
    MEM_WRITE64(0x08000100, 0x1122334455667788ull);
    CHECK(MEM_READ64(0x08000100) == 0x1122334455667788ull);
}

TEST_CASE("little_endian_bytes") {
    ensure_mem();
    REQUIRE(fab::mem_map(0x08000000, 0x2000, true));
    MEM_WRITE32(0x08000200, 0x11223344u);
    CHECK(MEM_READ8(0x08000200) == 0x44);
    CHECK(MEM_READ16(0x08000202) == 0x1122);
}

TEST_CASE("fault_reports_guest_address") {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --fault-probe";

    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    REQUIRE(CreatePipe(&rd, &wr, &sa, 0));
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdError = wr;
    si.hStdOutput = wr;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    REQUIRE(CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi));
    CloseHandle(wr);
    std::string out;
    char buf[256];
    DWORD n;
    while (ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n) out.append(buf, n);
    WaitForSingleObject(pi.hProcess, 10000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread); CloseHandle(rd);
    CHECK(code == 3);
    CHECK(out.find("addr=0x50000000") != std::string::npos);
    CHECK(out.find("last_pc_write=0x") != std::string::npos);
    CHECK(out.find("host_rip=0x") != std::string::npos);
    CHECK(out.find("guest_fn=0x00100000") != std::string::npos);
}
