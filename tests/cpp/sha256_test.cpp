#include "doctest/doctest.h"

#include <cstdint>
#include <string>
#include <vector>

#include "runtime/sha256.hpp"
#include "runtime/loader.hpp"

TEST_SUITE("sha256") {

    TEST_CASE("sha256 known vectors") {
        // Empty input: nullptr with length 0 must still produce the empty-message digest.
        CHECK(fab::sha256_hex(nullptr, 0) ==
              "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

        const std::string abc = "abc";
        CHECK(fab::sha256_hex(reinterpret_cast<const uint8_t*>(abc.data()), abc.size()) ==
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

        const std::string block =
            "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
        REQUIRE(block.size() == 56);
        CHECK(fab::sha256_hex(reinterpret_cast<const uint8_t*>(block.data()), block.size()) ==
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

        // One million 'a' bytes: exercises multi-block padding.
        const std::vector<uint8_t> million(1000000, static_cast<uint8_t>('a'));
        CHECK(fab::sha256_hex(million.data(), million.size()) ==
              "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

        // Output must be lowercase hex of exactly 64 characters.
        const std::string digest = fab::sha256_hex(nullptr, 0);
        CHECK(digest.size() == 64);
        for (char c : digest) {
            const bool is_digit = (c >= '0') && (c <= '9');
            const bool is_lower = (c >= 'a') && (c <= 'f');
            CHECK((is_digit || is_lower));
        }
    }

    TEST_CASE("sha256 padding boundaries") {
        struct BoundaryCase {
            size_t len;
            const char* expected_hex;
        };

        // Reference digests from Python hashlib.
        const BoundaryCase cases[] = {
            {55, "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318"},
            {56, "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a"},
            {63, "7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34"},
            {64, "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb"},
            {65, "635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0"},
        };

        for (const BoundaryCase& tc : cases) {
            CAPTURE(tc.len);
            const std::vector<uint8_t> input(tc.len, static_cast<uint8_t>('a'));
            REQUIRE(input.size() == tc.len);
            CHECK(fab::sha256_hex(input.data(), input.size()) == tc.expected_hex);
        }
    }

}  // sha256

TEST_SUITE("loader") {

    TEST_CASE("code_matches_sha256 accepts the right digest in either case and reports mismatches") {
        const std::vector<uint8_t> code = {
            static_cast<uint8_t>('a'),
            static_cast<uint8_t>('b'),
            static_cast<uint8_t>('c'),
        };

        // Upper-case expected digest must still match (case-insensitive comparison).
        SUBCASE("upper case expected digest matches") {
            std::string actual;
            CHECK(fab::code_matches_sha256(
                      code,
                      "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD",
                      &actual));
            CHECK(actual == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        }

        SUBCASE("lower case expected digest matches") {
            std::string actual;
            CHECK(fab::code_matches_sha256(
                      code,
                      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
                      &actual));
            CHECK(actual == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        }

        SUBCASE("wrong digest returns false but still reports the real digest") {
            std::string actual;
            CHECK_FALSE(fab::code_matches_sha256(
                code,
                "0000000000000000000000000000000000000000000000000000000000000000",
                &actual));
            CHECK(actual == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        }

        SUBCASE("empty expected digest returns false") {
            std::string actual;
            CHECK_FALSE(fab::code_matches_sha256(code, "", &actual));
            CHECK(actual == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        }

        SUBCASE("null actual pointer is tolerated") {
            CHECK(fab::code_matches_sha256(
                code, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", nullptr));
            CHECK_FALSE(fab::code_matches_sha256(
                code, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ae", nullptr));
        }
    }

}  // loader
