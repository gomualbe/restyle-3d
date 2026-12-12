#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include "fabstyle/cpu_context.h"

namespace fab {

// Segment layout from original_assets/exheader.json (text/rodata/data addresses and sizes).
struct ExHeaderInfo {
    uint32_t text_addr, text_size;
    uint32_t rodata_addr, rodata_size;
    uint32_t data_addr, data_size;
    uint32_t bss_size, stack_size;
};

// Reads the fields above from the exheader JSON file at `path`.
bool load_exheader(const std::filesystem::path& path, ExHeaderInfo& out);

// Maps and copies text, rodata and data (file offset = VA - text_addr), zeroes BSS right after
// .data, maps the stack and the TLS page, and sets ctx.r[13], ctx.tls and ctx.r[15].
bool load_code(const std::vector<uint8_t>& code, const ExHeaderInfo& eh, CPUContext& ctx);

// Computes the SHA-256 of `code`, stores its lowercase hex digest in *actual_hex
// when that pointer is non-null, and returns true when the digest equals
// expected_hex (compared case-insensitively; an empty expected_hex never matches).
bool code_matches_sha256(const std::vector<uint8_t>& code, const std::string& expected_hex, std::string* actual_hex);

}  // namespace fab
