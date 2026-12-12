#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace fab {

// SHA-256 (FIPS 180-4) of `data[0..len)` as 64 lowercase hex characters. `data` may be null when len is 0.
std::string sha256_hex(const uint8_t* data, size_t len);

}  // namespace fab
