#include "runtime/loader.hpp"
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>
#include "runtime/sha256.hpp"
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "fabstyle/mem.h"
#include "runtime/memory.hpp"

namespace {

// Reads the number that follows "key": after position `from` in a JSON text.
bool json_num_after(const std::string& s, size_t from, const char* key, uint32_t& out)
{
    if (key == nullptr) return false;
    const std::string needle = std::string("\"") + key + "\"";
    const size_t p = s.find(needle, from);
    if (p == std::string::npos) return false;

    size_t i = p + needle.size();
    while (i < s.size() && s[i] == ' ') ++i;
    if (i >= s.size() || s[i] != ':') return false;
    ++i;
    while (i < s.size() && s[i] == ' ') ++i;

    uint64_t acc = 0;
    size_t digits = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
        const uint64_t d = static_cast<uint64_t>(s[i] - '0');
        if (acc > (UINT64_MAX - d) / 10ULL) return false;
        acc = acc * 10ULL + d;
        ++digits;
        ++i;
    }

    if (digits == 0) return false;
    if (acc > static_cast<uint64_t>(UINT32_MAX)) return false;

    out = static_cast<uint32_t>(acc);
    return true;
}

}  // namespace

namespace fab {

bool load_exheader(const std::filesystem::path& path, ExHeaderInfo& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    const std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    const size_t t = s.find("\"text\"");
    const size_t r = s.find("\"rodata\"");
    const size_t d = s.find("\"data\"");
    if (t == std::string::npos || r == std::string::npos || d == std::string::npos) return false;

    return json_num_after(s, t, "addr", out.text_addr) && json_num_after(s, t, "size", out.text_size)
        && json_num_after(s, r, "addr", out.rodata_addr) && json_num_after(s, r, "size", out.rodata_size)
        && json_num_after(s, d, "addr", out.data_addr) && json_num_after(s, d, "size", out.data_size)
        && json_num_after(s, 0, "bss_size", out.bss_size)
        && json_num_after(s, 0, "stack_size", out.stack_size);
}

bool load_code(const std::vector<uint8_t>& code, const ExHeaderInfo& eh, CPUContext& ctx)
{
    if (eh.text_addr == 0u) return false;
    auto file_off = [&eh](uint32_t a) -> size_t { return static_cast<size_t>(a - eh.text_addr); };

    const uint64_t data_end_off = file_off(eh.data_addr) + eh.data_size;
    if (code.size() < data_end_off) return false;

    struct Sec { uint32_t addr; size_t size; };
    const Sec secs[] = {
        { eh.text_addr,   static_cast<size_t>(eh.rodata_addr - eh.text_addr) },
        { eh.rodata_addr, eh.rodata_size },
        { eh.data_addr,   eh.data_size }
    };

    for (const Sec& s : secs) {
        if (!mem_map(s.addr, static_cast<uint32_t>(s.size), true)) return false;
        std::memcpy(MEM_PTR(s.addr), code.data() + file_off(s.addr), s.size);
    }

    const uint32_t data_end = eh.data_addr + eh.data_size;
    if (!mem_map(data_end, eh.bss_size, true)) return false;
    std::memset(MEM_PTR(data_end), 0, eh.bss_size);

    const uint32_t stack_size = eh.stack_size == 0u ? 0x4000u : (eh.stack_size + 0xFFFu) & ~0xFFFu;
    if (!mem_map(0x10000000u - stack_size, stack_size, true)) return false;
    if (!mem_map(0x1FF82000u, 0x1000u, true)) return false;

    std::memset(&ctx, 0, sizeof ctx);
    ctx.r[13] = 0x10000000u;
    ctx.tls = 0x1FF82000u;
    ctx.r[15] = 0x00100000u;
    return true;
}

bool code_matches_sha256(const std::vector<uint8_t>& code, const std::string& expected_hex, std::string* actual_hex) {
    const std::string digest = sha256_hex(code.data(), code.size());

    if (actual_hex != nullptr) {
        *actual_hex = digest;
    }

    std::string expected;
    expected.reserve(expected_hex.size());
    for (unsigned char c : expected_hex) {
        expected.push_back(static_cast<char>(std::tolower(c)));
    }

    return !expected.empty() && digest == expected;
}

}  // namespace fab
