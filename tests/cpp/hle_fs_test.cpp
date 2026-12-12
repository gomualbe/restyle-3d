#include "doctest/doctest.h"

#include <filesystem>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <thread>
#include <iterator>
#include <optional>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <thread>
#include <iterator>
#include <optional>
#include <system_error>
#include <optional>
#include <string>

#include "hle/fs_archive.hpp"
#include "platform/utf8path.hpp"

#include <chrono>
#include <cstdio>
#include <csetjmp>
#include <functional>
#include <future>
#include <memory>
#include <thread>

#include "fabstyle/cpu_context.h"
#include "fabstyle/guest_control.h"
#include "fabstyle/mem.h"
#include "hle/ipc.hpp"
#include "hle/service.hpp"
#include "hle/fs_user.hpp"
#include "hle/romfs_builder.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/svc.hpp"
#include "runtime/memory.hpp"

using fab::kern::reset_memory_for_tests;
using fab::kern::reset_objects_for_tests;

using fab::hle::safe_join;
using fab::hle::resolve_romfs_file;
using fab::hle::FsRoots;
using fab::hle::ArchiveKind;
using fab::hle::archive_kind_for;
using fab::hle::archive_root;
using fab::hle::check_archive_open;
using fab::hle::host_read_file;
using fab::hle::host_write_file;

TEST_CASE("fs path escape rejected") {
    const std::filesystem::path root = std::filesystem::path("fs_root_test");

    // Rejected guest paths: escapes, absolute paths, drive letters / UNC, redundant separators, trailing slash.
    CHECK(!safe_join(root, u"..").has_value());
    CHECK(!safe_join(root, u"a/../x").has_value());
    CHECK(!safe_join(root, u"../x").has_value());
    CHECK(!safe_join(root, u"/../x").has_value());
    CHECK(!safe_join(root, u"C:x").has_value());
    CHECK(!safe_join(root, u"C:\\x").has_value());
    CHECK(!safe_join(root, u"\\\\x").has_value());
    CHECK(!safe_join(root, u"a//b").has_value());
    CHECK(!safe_join(root, u"a/").has_value());

    // Empty guest path is not an escape: it resolves to the root itself.
    const auto empty = safe_join(root, u"");
    CHECK(empty.has_value());
    CHECK(*empty == root);

    // Ordinary relative path joins cleanly under the root.
    const auto joined = safe_join(root, u"a/b.bin");
    CHECK(joined.has_value());
    CHECK(*joined == (root / "a" / "b.bin"));
}

static std::filesystem::path make_fs_test_root(const std::string& name)
{
    const std::filesystem::path base =
        std::filesystem::temp_directory_path() / "fabstyle_fs_tests" / fab::path_from_utf8(name);
    std::error_code ec;
    std::filesystem::remove_all(base, ec);
    std::filesystem::create_directories(base, ec);
    return base;
}

static void write_fs_test_file(const std::filesystem::path& p, const std::string& data)
{
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);  // ignore errors

    std::ofstream out(p, std::ios::binary);
    if (out) {
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
    }
}

TEST_CASE("romfs overlay wins over base") {
    const auto root = make_fs_test_root("overlay_wins");
    const std::filesystem::path base{root / "base"};
    const std::filesystem::path overlay{root / "overlay"};

    write_fs_test_file(base / "data" / "a.bin", "BASE");
    write_fs_test_file(overlay / "data" / "a.bin", "OVER");

    const FsRoots r{base, overlay, {}, {}};

    const auto resolved = resolve_romfs_file(r, u"data/a.bin");
    CHECK(resolved.has_value());
    if (resolved) {
        CHECK(*resolved == overlay / "data" / "a.bin");
    }
}

TEST_CASE("romfs base used when overlay missing") {
    const auto root = make_fs_test_root("base_only");
    const std::filesystem::path base{root / "base"};
    const std::filesystem::path overlay{root / "overlay"};

    write_fs_test_file(base / "data" / "a.bin", "BASE");
    CHECK_FALSE(std::filesystem::exists(overlay));

    const FsRoots r{base, overlay, {}, {}};

    const auto resolved = resolve_romfs_file(r, u"data/a.bin");
    CHECK(resolved.has_value());
    if (resolved) {
        CHECK(*resolved == base / "data" / "a.bin");
    }
}

TEST_CASE("jp has no romfs overlay") {
    const auto root = make_fs_test_root("jp_no_overlay");
    const std::filesystem::path base{root / "base"};

    write_fs_test_file(base / "data" / "a.bin", "BASE");

    const FsRoots r{base, {}, {}, {}};

    const auto resolved = resolve_romfs_file(r, u"data/a.bin");
    CHECK(resolved.has_value());
    if (resolved) {
        CHECK(*resolved == base / "data" / "a.bin");
    }

    CHECK_FALSE(resolve_romfs_file(r, u"../x").has_value());
}

TEST_CASE("archives under non-ascii root") {
    const auto base = make_fs_test_root("Prova Citt\xC3\xA0");

    FsRoots r{ base / "romfs", {}, base / "savedata", base / "extdata" };
    write_fs_test_file(base / "romfs" / "data" / "a.bin", "R");

    CHECK(archive_kind_for(0x3) == ArchiveKind::RomFs);

    const auto rom = archive_root(r, ArchiveKind::RomFs, 0);
    REQUIRE(rom.has_value());
    CHECK(check_archive_open(ArchiveKind::RomFs, *rom) == 0u);

    const auto save = archive_root(r, ArchiveKind::SaveData, 0);
    REQUIRE(save.has_value());
    CHECK_FALSE(std::filesystem::exists(*save));
    CHECK(check_archive_open(ArchiveKind::SaveData, *save) == 0xC8A04554u);

    std::filesystem::create_directories(base / "savedata");
    CHECK(check_archive_open(ArchiveKind::SaveData, *save) == 0u);

    const auto ext = archive_root(r, ArchiveKind::ExtSaveData, 0x0000000000001234ULL);
    REQUIRE(ext.has_value());
    CHECK(ext->filename().string() == "0000000000001234");

    const auto f = resolve_romfs_file(r, u"data/a.bin");
    CHECK(f.has_value());
}

TEST_CASE("savedata lifecycle and read at offset") {
  const auto root = make_fs_test_root("savedata_lifecycle");
  FsRoots r{ {}, {}, root / "savedata", {} };
  const auto save_opt = archive_root(r, ArchiveKind::SaveData, 0);
  REQUIRE(save_opt.has_value());
  const std::filesystem::path save = *save_opt;

  // 1. Folder missing -> not formatted
  CHECK(check_archive_open(ArchiveKind::SaveData, save) == 0xC8A04554u);

  // 2. Format: create the archive folder
  REQUIRE(std::filesystem::create_directories(save));
  CHECK(check_archive_open(ArchiveKind::SaveData, save) == 0u);

  // 3. Create/write a file inside the archive
  const std::string payload = "0123456789";
  const auto* p = reinterpret_cast<const uint8_t*>(payload.data());
  CHECK(host_write_file(save / "a.bin", 0, p, payload.size()));

  // 4. Read at offset/size
  std::uint8_t buf[4] = {};
  CHECK(host_read_file(save / "a.bin", 3, buf, 4) == 4u);
  CHECK(std::memcmp(buf, "3456", 4) == 0);

  // 5. Read past end returns only the available bytes
  std::uint8_t tail[4] = {};
  CHECK(host_read_file(save / "a.bin", 8, tail, 4) == 2u);
  CHECK(std::memcmp(tail, "89", 2) == 0);

  // 6. Rename inside the archive
  std::error_code ec;
  std::filesystem::rename(save / "a.bin", save / "b.bin", ec);
  CHECK(!ec);
  CHECK(std::filesystem::exists(save / "b.bin", ec));
  CHECK(!std::filesystem::exists(save / "a.bin"));

  // 7. Delete inside the archive
  CHECK(std::filesystem::remove(save / "b.bin", ec));
  CHECK(!ec);
  CHECK(!std::filesystem::exists(save / "b.bin"));
}

TEST_CASE("safe_join accepts non-ascii guest names") {
  const auto root = std::filesystem::path("fs_root_test");

  SUBCASE("valid non-ascii name is joined as utf8 path components") {
    const auto r = safe_join(root, u"Citt\u00e0/\U0001F600.bin");
    REQUIRE(r.has_value());
    CHECK(r->u8string() == (root / fab::path_from_utf8("Citt\xC3\xA0") / fab::path_from_utf8("\xF0\x9F\x98\x80.bin")).u8string());
  }

  SUBCASE("unpaired high surrogate is rejected") {
    const auto bad = std::u16string_view(u"a\xD800" u"b", 3);
    CHECK_FALSE(safe_join(root, bad).has_value());
  }

  SUBCASE("embedded NUL is rejected") {
    const auto with_nul = std::u16string_view(u"a\0b", 3);
    CHECK_FALSE(safe_join(root, with_nul).has_value());
  }

  SUBCASE("colon is rejected") {
    CHECK_FALSE(safe_join(root, u"C:\u00e0").has_value());
  }
}

// ---- guest memory harness (copied from hle_ipc_test.cpp) ----
namespace {

const uint32_t kGuestStr = 0x00100000u;
const uint32_t kTls      = 0x1FF82000u;

void hle_setup() {
    fab::mem_init();
    if (!fab::mem_is_mapped(kGuestStr)) {
        fab::mem_map(kGuestStr, 0x1000u, true);
    }
    if (!fab::mem_is_mapped(kTls)) {
        fab::mem_map(kTls, 0x1000u, true);
    }

    reset_objects_for_tests();
    reset_memory_for_tests();
    fab::kern::reset_svc_for_tests();
    fab::hle::reset_for_tests();
    fab::kern::set_log_sink(nullptr);
    fab::kern::g_trace_svc = false;
}

void write_guest_cstr(uint32_t addr, const char* s) {
    for (const char* p = s;; ++p) {
        MEM_WRITE8(addr, static_cast<uint8_t>(*p));
        if (*p == '\0') break;
        ++addr;
    }
}

void write_guest_word(uint32_t addr, uint32_t v) {
    MEM_WRITE32(addr, v);
}

uint32_t read_guest_word(uint32_t addr) {
    return static_cast<uint32_t>(MEM_READ32(addr));
}

bool run_as_driver(std::function<void(fab::kern::KThread*)> body,
                   std::chrono::milliseconds limit) {
    fab::kern::Scheduler::get().reset_for_tests();

    auto done = std::make_shared<std::promise<void>>();
    std::future<void> fut = done->get_future();

    std::thread driver([body, done]() {
        auto d = std::make_shared<fab::kern::KThread>();
        d->id = 0u;
        d->priority = 0x3F;
        d->processor = 0;
        d->ctx = CPUContext{};
        d->ctx.tls = kTls;
        d->mxcsr = 0x1F80u;

        fab::kern::Scheduler::get().adopt_current(d.get());
        body(d.get());
        fab::kern::Scheduler::get().exit_current();

        done->set_value();
    });

    driver.detach();

    return fut.wait_for(limit) == std::future_status::ready;
}

}  // namespace

using fab::hle::make_header;

static uint32_t send_ipc(uint32_t port, uint32_t cmd, const std::vector<uint32_t>& normal, const std::vector<uint32_t>& trans) {
    const uint32_t base = kTls + 0x80;

    MEM_WRITE32(base + 0 * 4, make_header(cmd, static_cast<uint32_t>(normal.size()), static_cast<uint32_t>(trans.size())));

    for (size_t i = 0; i < normal.size(); ++i)
        MEM_WRITE32(base + (1 + i) * 4, normal[i]);

    const size_t trans_off = 1 + normal.size();
    for (size_t i = 0; i < trans.size(); ++i)
        MEM_WRITE32(base + (trans_off + i) * 4, trans[i]);

    return fab::hle::ipc_request(port);
}

static uint32_t resp_word(uint32_t index) {
  return static_cast<uint32_t>(MEM_READ32(kTls + 0x80u + 4u * index));
}

static void put_static_desc(std::vector<uint32_t>& trans, uint32_t id,
                            uint32_t addr, uint32_t size) {
  trans.push_back((size << 14) | (id << 10) | 0x2u);
  trans.push_back(addr);
}

static void put_mapped_desc(std::vector<uint32_t>& trans, uint32_t perm,
                            uint32_t addr, uint32_t size) {
  trans.push_back((size << 4) | 0x8u | (perm << 1));
  trans.push_back(addr);
}

TEST_CASE("fs:USER real ABI: format, archive, file write/read, rename, delete") {
    hle_setup();
    fab::hle::set_strict(false);
    const auto root = make_fs_test_root("abi_lifecycle");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", {}, root / "savedata", root / "extdata"});

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("fs:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        // 1. FormatSaveData
        {
            const uint32_t r = send_ipc(port, 0x084Cu, {4u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}, {});
            (void)r;
            CHECK(resp_word(1) == 0u);
        }

        // 2. OpenArchive SaveData
        uint32_t arch = 0;
        {
            std::vector<uint32_t> trans;
            put_static_desc(trans, 0u, kGuestStr, 0u);
            send_ipc(port, 0x080Cu, {4u, 1u, 0u}, trans);
            CHECK(resp_word(1) == 0u);
            if (resp_word(1) != 0u) return;
            arch = resp_word(2);
            CHECK(resp_word(3) == 0u);
        }

        // 3. OpenFile "a.bin" with create|write
        uint32_t fh = 0;
        {
            const char name[6] = {'a', '.', 'b', 'i', 'n', '\0'};
            for (size_t i = 0; i < sizeof(name); ++i) MEM_WRITE8(kGuestStr + i, static_cast<uint8_t>(name[i]));

            std::vector<uint32_t> trans;
            put_static_desc(trans, 0u, kGuestStr, 6u);
            send_ipc(port, 0x0802u, {0u, arch, 0u, 3u, 6u, 0x6u, 0u}, trans);
            CHECK(resp_word(1) == 0u);
            if (resp_word(1) != 0u) return;
            CHECK(resp_word(2) == 0x10u);
            fh = resp_word(3);
        }
        if (fh == 0u) return;

        // 4. Write 4 bytes "ABCD" at kGuestStr+0x100
        {
            const char data[5] = {'A', 'B', 'C', 'D', '\0'};
            for (size_t i = 0; i < sizeof(data); ++i) MEM_WRITE8(kGuestStr + 0x100u + i, static_cast<uint8_t>(data[i]));

            std::vector<uint32_t> trans;
            put_mapped_desc(trans, 1u, kGuestStr + 0x100u, 4u);
            send_ipc(fh, 0x0803u, {0u, 0u, 4u, 0u}, trans);
            CHECK(resp_word(1) == 0u);
            if (resp_word(1) != 0u) return;
            CHECK(resp_word(2) == 4u);
        }

        // 5. Read 2 bytes at offset 2
        {
            std::vector<uint32_t> trans;
            put_mapped_desc(trans, 2u, kGuestStr + 0x200u, 2u);
            send_ipc(fh, 0x0802u, {2u, 0u, 2u}, trans);
            CHECK(resp_word(1) == 0u);
            if (resp_word(1) != 0u) return;
            CHECK(resp_word(2) == 2u);
            CHECK(MEM_READ8(kGuestStr + 0x200u) == static_cast<uint8_t>('C'));
            CHECK(MEM_READ8(kGuestStr + 0x201u) == static_cast<uint8_t>('D'));
        }

        // 6. Close file
        {
            send_ipc(fh, 0x0808u, {}, {});
            CHECK(resp_word(1) == 0u);
        }

        // 7. Rename a.bin -> b.bin
        {
            const char src[6] = {'a', '.', 'b', 'i', 'n', '\0'};
            const char dst[6] = {'b', '.', 'b', 'i', 'n', '\0'};
            for (size_t i = 0; i < sizeof(src); ++i) MEM_WRITE8(kGuestStr + 0x400u + i, static_cast<uint8_t>(src[i]));
            for (size_t i = 0; i < sizeof(dst); ++i) MEM_WRITE8(kGuestStr + 0x500u + i, static_cast<uint8_t>(dst[i]));

            std::vector<uint32_t> trans;
            put_static_desc(trans, 1u, kGuestStr + 0x400u, 6u);
            put_static_desc(trans, 2u, kGuestStr + 0x500u, 6u);
            send_ipc(port, 0x0805u, {0u, arch, 0u, 3u, 6u, arch, 0u, 3u, 6u}, trans);
            CHECK(resp_word(1) == 0u);
            if (resp_word(1) != 0u) return;
            CHECK(std::filesystem::exists(root / "savedata" / "b.bin"));
            CHECK(!std::filesystem::exists(root / "savedata" / "a.bin"));
        }

        // 8. Delete b.bin
        {
            const char dst[6] = {'b', '.', 'b', 'i', 'n', '\0'};
            for (size_t i = 0; i < sizeof(dst); ++i) MEM_WRITE8(kGuestStr + 0x400u + i, static_cast<uint8_t>(dst[i]));

            std::vector<uint32_t> trans;
            put_static_desc(trans, 0u, kGuestStr + 0x400u, 6u);
            send_ipc(port, 0x0804u, {0u, arch, 0u, 3u, 6u}, trans);
            CHECK(resp_word(1) == 0u);
            if (resp_word(1) != 0u) return;
            CHECK(!std::filesystem::exists(root / "savedata" / "b.bin"));
        }

        // 9. CloseArchive
        {
            send_ipc(port, 0x080Eu, {arch, 0u}, {});
            CHECK(resp_word(1) == 0u);
        }
    }, std::chrono::milliseconds(2000));

    REQUIRE(finished);
}

TEST_CASE("fs:USER real ABI: create directory, open it, list entries with attributes") {
    hle_setup();
    fab::hle::set_strict(false);

    const auto root = make_fs_test_root("abi_dir");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", {}, root / "savedata", root / "extdata"});

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        // 1. connect to fs:USER
        uint32_t port = 0u;
        const int conn = fab::hle::ipc_connect("fs:USER", &port);
        CHECK(conn == 0);
        CHECK(port != 0u);
        if (port == 0u) return;

        // 2. FormatSaveData
        send_ipc(port, 0x084Cu, {4u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}, {});
        CHECK(resp_word(1) == 0u);

        // 3. OpenArchive (SaveData)
        {
            std::vector<uint32_t> trans;
            put_static_desc(trans, 0u, kGuestStr, 0u);
            send_ipc(port, 0x080Cu, {4u, 1u, 0u}, trans);
            const uint32_t result = resp_word(1);
            CHECK(result == 0u);
            const uint32_t arch = resp_word(2);
            CHECK(resp_word(3) == 0u);
            if (result != 0u) return;

            // 4. CreateDirectory "sub"
            MEM_WRITE8(kGuestStr + 0, 's');
            MEM_WRITE8(kGuestStr + 1, 'u');
            MEM_WRITE8(kGuestStr + 2, 'b');
            MEM_WRITE8(kGuestStr + 3, 0);
            std::vector<uint32_t> trans4;
            put_static_desc(trans4, 0u, kGuestStr, 4u);
            send_ipc(port, 0x0809u, {0u, arch, 0u, 3u, 4u, 0u}, trans4);
            CHECK(resp_word(1) == 0u);
            CHECK(std::filesystem::is_directory(root / "savedata" / "sub"));

            // 5. host-side file "y.bin" with two bytes
            std::filesystem::create_directories(root / "savedata" / "sub");
            {
                std::ofstream out(root / "savedata" / "sub" / "y.bin", std::ios::binary | std::ios::trunc);
                CHECK(out.is_open());
                if (out.is_open()) {
                    out.write("ab", 2);
                    out.flush();
                    CHECK(static_cast<bool>(out));
                }
            }

            // 6. OpenDirectory "sub"
            MEM_WRITE8(kGuestStr + 0, 's');
            MEM_WRITE8(kGuestStr + 1, 'u');
            MEM_WRITE8(kGuestStr + 2, 'b');
            MEM_WRITE8(kGuestStr + 3, 0);
            std::vector<uint32_t> trans6;
            put_static_desc(trans6, 0u, kGuestStr, 4u);
            send_ipc(port, 0x080Bu, {arch, 0u, 3u, 4u}, trans6);
            CHECK(resp_word(1) == 0u);
            CHECK(resp_word(2) == 0x10u);
            const uint32_t dh = resp_word(3);

            // 7. directory Read: one entry into the mapped buffer
            {
                std::vector<uint32_t> trans7;
                put_mapped_desc(trans7, 2u, kGuestStr + 0x300, 0x228u * 4u);
                send_ipc(dh, 0x0801u, {4u}, trans7);
                CHECK(resp_word(1) == 0u);
                CHECK(resp_word(2) == 1u);

                // 8. entry 0 attributes
                const uint32_t ent = kGuestStr + 0x300;
                const char expect[5] = {'y', '.', 'b', 'i', 'n'};
                for (uint32_t i = 0u; i < 5u; ++i) {
                    CHECK(MEM_READ16(ent + 2u * i) == static_cast<uint16_t>(expect[i]));
                }
                CHECK(MEM_READ8(ent + 0x21Au) == 1u);   // valid entry
                CHECK(MEM_READ8(ent + 0x21Cu) == 0u);   // not a directory

                uint64_t size = 0u;
                for (uint32_t i = 0u; i < 8u; ++i) {
                    size |= static_cast<uint64_t>(MEM_READ8(ent + 0x220u + i)) << (8u * i);
                }
                CHECK(size == 2u);
            }

            // 9. directory Close
            send_ipc(dh, 0x0802u, {}, {});
            CHECK(resp_word(1) == 0u);

            // 10. CloseArchive
            send_ipc(port, 0x080Eu, {arch, 0u}, {});
            CHECK(resp_word(1) == 0u);
        }
    }, std::chrono::milliseconds(2000));

    REQUIRE(finished);
}

TEST_CASE("fs:USER real ABI: unformatted SaveData and path type/NUL/leading slash rules") {
    hle_setup();
    fab::hle::set_strict(false);           // AFTER hle_setup

    const auto root = make_fs_test_root("abi_paths");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", {}, root / "savedata", root / "extdata"});
    // savedata folder deliberately NOT created yet

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        // 1. connect to fs:USER
        uint32_t port = 0;
        fab::hle::ipc_connect("fs:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        // 2. OpenArchive SaveData while the folder does not exist -> must fail
        {
            std::vector<uint32_t> trans;
            put_static_desc(trans, 0u, kGuestStr, 0u);
            send_ipc(port, 0x080Cu, {4u, 1u, 0u}, trans);
            CHECK(resp_word(1) == 0xC8A04554u);
            if (resp_word(1) != 0xC8A04554u) return;
        }

        // 3. create the savedata folder + a.bin ("xyz") on the host side
        std::filesystem::create_directories(root / "savedata");
        {
            std::ofstream out(root / "savedata" / "a.bin", std::ios::binary | std::ios::trunc);
            out.write("xyz", 3);
            out.close();
        }

        // 4. OpenArchive SaveData again -> must succeed, grab the archive handle
        uint32_t arch = 0;
        {
            std::vector<uint32_t> trans;
            put_static_desc(trans, 0u, kGuestStr, 0u);
            send_ipc(port, 0x080Cu, {4u, 1u, 0u}, trans);
            CHECK(resp_word(1) == 0u);
            if (resp_word(1) != 0u) return;
            arch = resp_word(2);
            if (arch == 0u) return;
        }

        // 5. leading-slash path, ASCII type 3, size includes the NUL terminator
        {
            const char p[] = "/a.bin";                 // 7 bytes incl NUL
            for (size_t i = 0; i <= sizeof(p) - 1u; ++i) MEM_WRITE8(kGuestStr + i, static_cast<uint8_t>(p[i]));

            std::vector<uint32_t> trans;
            put_static_desc(trans, 0u, kGuestStr, 7u);
            send_ipc(port, 0x0802u, {0u, arch, 0u, 3u, 7u, 0x1u, 0u}, trans);
            CHECK(resp_word(1) == 0u);
            if (resp_word(1) != 0u) return;
            CHECK(resp_word(2) == 0x10u);              // move-handle marker in value slot 1
            const uint32_t fh = resp_word(3);          // file handle in value slot 2
            send_ipc(fh, 0x0808u, {}, {});             // close the file
        }

        // 6. UTF-16 path type 4: "a.bin" + 0x0000 terminator at kGuestStr+0x100 (12 bytes)
        {
            const char name[] = "a.bin";
            for (size_t i = 0; i < 5u; ++i) {          // 4 chars + NUL unit
                MEM_WRITE8(kGuestStr + 0x100u + i * 2u, static_cast<uint8_t>(name[i]));
                MEM_WRITE8(kGuestStr + 0x100u + i * 2u + 1u, 0u);
            }

            std::vector<uint32_t> trans;
            put_static_desc(trans, 0u, kGuestStr + 0x100u, 12u);
            send_ipc(port, 0x0802u, {0u, arch, 0u, 4u, 12u, 0x1u, 0u}, trans);
            CHECK(resp_word(1) == 0u);
        }

        // 7. escaping path "../x" must be rejected with some error code
        {
            const char p[] = "../x";                   // 5 bytes incl NUL
            for (size_t i = 0; i <= sizeof(p) - 1u; ++i) MEM_WRITE8(kGuestStr + 0x200u + i, static_cast<uint8_t>(p[i]));

            std::vector<uint32_t> trans;
            put_static_desc(trans, 0u, kGuestStr + 0x200u, 5u);
            send_ipc(port, 0x0802u, {0u, arch, 0u, 3u, 5u, 0x1u, 0u}, trans);
            CHECK(resp_word(1) != 0u);
        }

        // 8. CloseArchive
        {
            send_ipc(port, 0x080Eu, {arch, 0u}, {});
            CHECK(resp_word(1) == 0u);
        }
    }, std::chrono::milliseconds(2000));

    REQUIRE(finished);
}

TEST_CASE("fs:USER real ABI: RomFS archive opens overlay file over base") {
    hle_setup();
    fab::hle::set_strict(false);

    const auto root = make_fs_test_root("abi_overlay");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", root / "overlay", root / "savedata", root / "extdata"});

    write_fs_test_file(root / "romfs" / "data" / "a.bin", "BASE");
    write_fs_test_file(root / "overlay" / "data" / "a.bin", "OVER");

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0u;
        const uint32_t rc = fab::hle::ipc_connect("fs:USER", &port);
        CHECK(rc == 0u);
        CHECK(port != 0u);
        if (rc != 0u || port == 0u) return;

        // 1. OpenArchive on RomFS root
        {
            std::vector<uint32_t> trans;
            put_static_desc(trans, 0u, kGuestStr, 0u);
            send_ipc(port, 0x080Cu, {3u, 1u, 0u}, trans);
            CHECK(resp_word(1) == 0u);
            if (resp_word(1) != 0u) return;
        }
        const uint32_t arch = resp_word(2);

        // path bytes "data/a.bin" + NUL at kGuestStr (11 bytes)
        const char path[] = "data/a.bin";
        for (size_t i = 0; i < sizeof(path); ++i) MEM_WRITE8(kGuestStr + i, static_cast<uint8_t>(path[i]));

        // 2. OpenFile "data/a.bin" read-only
        std::vector<uint32_t> trans_open;
        put_static_desc(trans_open, 0u, kGuestStr, 11u);
        send_ipc(port, 0x0802u, {0u, arch, 0u, 3u, 11u, 0x1u, 0u}, trans_open);
        CHECK(resp_word(1) == 0u);
        if (resp_word(1) != 0u) return;
        CHECK(resp_word(2) == 0x10u);
        const uint32_t fh = resp_word(3);
        if (fh == 0u) return;

        // 3. Read 4 bytes at offset 0 -> overlay content wins over base
        {
            std::vector<uint32_t> trans_read;
            put_mapped_desc(trans_read, 2u, kGuestStr + 0x100u, 4u);
            send_ipc(fh, 0x0802u, {0u, 0u, 4u}, trans_read);
            CHECK(resp_word(1) == 0u);
            if (resp_word(1) != 0u) return;
            CHECK(resp_word(2) == 4u);

            const uint8_t expect[4] = {static_cast<uint8_t>('O'), static_cast<uint8_t>('V'),
                                       static_cast<uint8_t>('E'), static_cast<uint8_t>('R')};
            for (uint32_t i = 0; i < 4u; ++i) {
                CHECK(MEM_READ8(kGuestStr + 0x100u + i) == expect[i]);
            }
        }

        // 4. Close the file session
        send_ipc(fh, 0x0808u, {}, {});
        CHECK(resp_word(1) == 0u);

        // 5. Writing through RomFS must be refused
        {
            std::vector<uint32_t> trans_wr;
            put_static_desc(trans_wr, 0u, kGuestStr, 11u);
            send_ipc(port, 0x0802u, {0u, arch, 0u, 3u, 11u, 0x2u, 0u}, trans_wr);
            CHECK(resp_word(1) != 0u);
        }

        // 6. Close the archive
        {
            send_ipc(port, 0x080Eu, {arch, 0u}, {});
            CHECK(resp_word(1) == 0u);
        }
    }, std::chrono::milliseconds(2000));

    REQUIRE(finished);
}

TEST_CASE("fs:USER real ABI: ExtSaveData create and open with binary lowpath") {
    hle_setup();
    fab::hle::set_strict(false);

    const auto root = make_fs_test_root("abi_ext");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", {}, root / "savedata", root / "extdata"});

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("fs:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        MEM_WRITE32(kGuestStr + 0, 0u);
        MEM_WRITE32(kGuestStr + 4, 0x1234u);
        MEM_WRITE32(kGuestStr + 8, 0u);

        std::vector<uint32_t> trans;
        put_static_desc(trans, 0u, kGuestStr, 12u);

        send_ipc(port, 0x080Cu, {6u, 2u, 12u}, trans);
        CHECK(resp_word(1) == 0xC8A04478u);

        send_ipc(port, 0x0851u, {0u, 0x1234u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}, {});
        CHECK(resp_word(1) == 0u);

        CHECK(std::filesystem::is_directory(root / "extdata" / "0000000000001234"));

        send_ipc(port, 0x080Cu, {6u, 2u, 12u}, trans);
        CHECK(resp_word(1) == 0u);
        const uint32_t arch = resp_word(2);
        CHECK(resp_word(3) == 0u);

        send_ipc(port, 0x080Eu, {arch, 0u}, {});
        CHECK(resp_word(1) == 0u);
    }, std::chrono::milliseconds(2000));

    REQUIRE(finished);
}

TEST_CASE("fs path leading slash is stripped, escapes still rejected") {
  const std::filesystem::path root = std::filesystem::path("fs_root_test");

  using fab::hle::safe_join;

  {
    auto joined = safe_join(root, u"/x");
    CHECK(joined.has_value());
    CHECK(*joined == (root / "x"));
  }

  {
    auto joined = safe_join(root, u"/a/b.bin");
    CHECK(joined.has_value());
    CHECK(*joined == root / "a" / "b.bin");
  }

  CHECK_FALSE(safe_join(root, u"/../x").has_value());
  CHECK_FALSE(safe_join(root, u"//x").has_value());
  CHECK_FALSE(safe_join(root, u"\\x").has_value());
  CHECK_FALSE(safe_join(root, u"C:/x").has_value());
}

TEST_CASE("fs:USER real ABI: OpenFileDirectly creates a SaveData file") {
    hle_setup();
    fab::hle::set_strict(false);

    const auto root = make_fs_test_root("abi_direct");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", {}, root / "savedata", root / "extdata"});

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0u;
        fab::hle::ipc_connect("fs:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        // FormatSaveData so the save-data archive exists.
        send_ipc(port, 0x084Cu, {4u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}, {});
        CHECK(resp_word(1) == 0u);

        // "c.bin\0" at kGuestStr + 0x100.
        const char path[] = {'c', '.', 'b', 'i', 'n', '\0'};
        for (std::size_t i = 0; i < sizeof(path); ++i) {
            MEM_WRITE8(kGuestStr + 0x100u + static_cast<uint32_t>(i), static_cast<uint8_t>(path[i]));
        }

        // Archive low path: empty (type 1, size 0). Static buffer 2 -> kGuestStr, size 0.
        std::vector<uint32_t> trans;
        put_static_desc(trans, 2u, kGuestStr, 0u);
        put_static_desc(trans, 0u, kGuestStr + 0x100u, 6u);

        const std::vector<uint32_t> normal{0u, 4u, 1u, 0u, 3u, 6u, 0x6u, 0u};
        send_ipc(port, 0x0803u, normal, trans);

        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0x10u);
        if (resp_word(1) != 0u) return;

        const uint32_t fh = resp_word(3);

        send_ipc(fh, 0x0808u, {}, {});
        CHECK(resp_word(1) == 0u);

        CHECK(std::filesystem::is_regular_file(root / "savedata" / "c.bin"));
    }, std::chrono::milliseconds(2000));

    REQUIRE(finished);
}

TEST_CASE("romfs image: overlay wins, nested and non-ASCII names read back") {
    const auto root = make_fs_test_root("romfs_image");
    write_fs_test_file(root / "base" / "data" / "a.bin", "BASE-A");
    write_fs_test_file(root / "base" / "data" / "sub" / "b.bin", "BB");
    write_fs_test_file(root / "base" / "data" / fab::path_from_utf8("Citt\xC3\xA0.bin"), "CC");   // UTF-8 name
    write_fs_test_file(root / "overlay" / "data" / "a.bin", "OVER-A");

    const auto out = root / "romfs.bin";
    CHECK(fab::hle::build_romfs_image(root / "base", root / "overlay", out));

    std::vector<uint8_t> img;
    {
        std::ifstream in(out, std::ios::binary);
        REQUIRE(in.good());
        img.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    REQUIRE(img.size() >= 0x28);

    const auto rd32 = [&](size_t o) -> uint32_t {
        if (o + 4 > img.size()) return 0xFFFFFFFFu;
        return static_cast<uint32_t>(img[o])
             | (static_cast<uint32_t>(img[o + 1]) << 8)
             | (static_cast<uint32_t>(img[o + 2]) << 16)
             | (static_cast<uint32_t>(img[o + 3]) << 24);
    };

    const auto rd64 = [&](size_t o) -> uint64_t {
        if (o + 8 > img.size()) return 0xFFFFFFFFFFFFFFFFull;
        uint64_t v = 0;
        for (size_t i = 0; i < 8; ++i)
            v |= static_cast<uint64_t>(img[o + i]) << (8 * i);
        return v;
    };

    const size_t dir_meta  = rd32(0x0C);
    const size_t file_meta = rd32(0x1C);
    const size_t file_data = rd32(0x24);

    const auto name_of = [&](size_t entry, bool dir) -> std::u16string {
        const size_t len   = rd32(entry + (dir ? 0x14 : 0x1C));
        const size_t start = entry + (dir ? 0x18 : 0x20);
        std::u16string s;
        for (size_t u = 0; u * 2 < len; ++u) {
            const size_t p = start + u * 2;
            if (p + 1 >= img.size()) break;
            s.push_back(static_cast<char16_t>(static_cast<uint32_t>(img[p]) | (static_cast<uint32_t>(img[p + 1]) << 8)));
        }
        return s;
    };

    const auto find_child = [&](uint32_t dir_off, const std::u16string& want, bool want_dir) -> std::optional<uint32_t> {
        if (want_dir) {
            uint32_t cur = rd32(dir_meta + static_cast<size_t>(dir_off) + 0x08);
            while (cur != 0xFFFFFFFFu) {
                const size_t e = dir_meta + cur;
                if (name_of(e, true) == want) return cur;
                cur = rd32(e + 0x04);
            }
        } else {
            uint32_t cur = rd32(dir_meta + static_cast<size_t>(dir_off) + 0x0C);
            while (cur != 0xFFFFFFFFu) {
                const size_t e = file_meta + cur;
                if (name_of(e, false) == want) return cur;
                cur = rd32(e + 0x04);
            }
        }
        return std::nullopt;
    };

    const auto read_file = [&](const std::vector<std::u16string>& path) -> std::string {
        uint32_t dir = 0;   // root directory entry, offset 0 in the directory table
        for (size_t i = 0; i < path.size(); ++i) {
            const bool last = (i + 1 == path.size());
            if (!last) {
                const auto child = find_child(dir, path[i], true);
                if (!child) return {};
                dir = *child;
            } else {
                const auto f = find_child(dir, path[i], false);
                if (!f) return {};
                const size_t   fe  = file_meta + *f;
                const uint64_t off = rd64(fe + 0x08);
                const uint64_t sz  = rd64(fe + 0x10);
                std::string s;
                for (uint64_t k = 0; k < sz; ++k) {
                    const size_t p = file_data + static_cast<size_t>(off) + static_cast<size_t>(k);
                    if (p >= img.size()) break;
                    s.push_back(static_cast<char>(img[p]));
                }
                return s;
            }
        }
        return {};
    };

    CHECK(rd32(0x00) == 0x28u);
    CHECK(read_file({u"data", u"a.bin"}) == "OVER-A");
    CHECK(read_file({u"data", u"sub", u"b.bin"}) == "BB");
    CHECK(read_file({u"data", u"Citt\u00e0.bin"}) == "CC");
    CHECK(read_file({u"data", u"missing.bin"}).empty());
}

TEST_CASE("romfs cache reused when unchanged and rebuilt when a source changes") {
    const auto root = make_fs_test_root("romfs_cache");
    write_fs_test_file(root/"base"/"data"/"a.bin", "AAAA");

    fab::hle::FsRoots roots{root/"base", {}, root/"savedata", root/"extdata", root/"cache"/"romfs_en.bin"};

    CHECK(fab::hle::ensure_romfs_image(roots));
    CHECK(std::filesystem::is_regular_file(roots.romfs_image));
    const auto t1 = std::filesystem::last_write_time(roots.romfs_image);

    // Sleep long enough that a rebuild would produce a different timestamp.
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));

    CHECK(fab::hle::ensure_romfs_image(roots));
    CHECK(std::filesystem::last_write_time(roots.romfs_image) == t1);

    // Mutate a source file so the cached image must be rebuilt.
    write_fs_test_file(root/"base"/"data"/"a.bin", "CHANGED-CONTENT");
    CHECK(fab::hle::ensure_romfs_image(roots));

    std::vector<uint8_t> bytes;
    {
        std::ifstream in(roots.romfs_image, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    const std::string needle = "CHANGED-CONTENT";
    const bool found = std::search(
        bytes.begin(), bytes.end(),
        reinterpret_cast<const uint8_t*>(needle.data()),
        reinterpret_cast<const uint8_t*>(needle.data()) + needle.size()) != bytes.end();
    CHECK(found);

    fab::hle::FsRoots bad{root/"base", {}, root/"savedata", root/"extdata", {}};
    CHECK_FALSE(fab::hle::ensure_romfs_image(bad));
}

TEST_CASE("fs:USER real ABI: OpenFileDirectly on RomFS reads the level-3 image header") {
    hle_setup();
    fab::hle::set_strict(false);

    const auto root = make_fs_test_root("abi_romfs_image");
    write_fs_test_file(root / "romfs" / "data" / "a.bin", "RAW");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", {}, root / "savedata", root / "extdata", root / "cache" / "romfs_en.bin"});

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        // 1. Connect to the fs:USER server port.
        uint32_t port = 0u;
        fab::hle::ipc_connect("fs:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        // 2. Archive low path: BINARY, 12 bytes, all zero.
        for (uint32_t i = 0u; i < 12u; ++i) {
            MEM_WRITE8(kGuestStr + i, 0u);
        }

        // 3. OpenFileDirectly: RomFS archive id 3, BINARY lowpath, EMPTY file path, read flags.
        std::vector<uint32_t> normal = {0u, 3u, 2u, 12u, 1u, 0u, 1u, 0u};
        std::vector<uint32_t> trans;
        put_static_desc(trans, 2u, kGuestStr, 12u);
        put_static_desc(trans, 0u, kGuestStr + 0x100u, 0u);

        send_ipc(port, 0x0803u, normal, trans);
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0x10u);
        const uint32_t fh = resp_word(3);
        if (resp_word(1) != 0u || fh == 0u) return;

        // 4. ReadFile on the returned handle: 4 bytes at offset 0 into a mapped buffer.
        std::vector<uint32_t> read_trans;
        put_mapped_desc(read_trans, 2u, kGuestStr + 0x200u, 4u);
        send_ipc(fh, 0x0802u, {0u, 0u, 4u}, read_trans);
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 4u);

        // 5. Level-3 image header: length field low byte is 0x28.
        CHECK(MEM_READ8(kGuestStr + 0x200u) == 0x28u);
        CHECK(MEM_READ8(kGuestStr + 0x201u) == 0u);

        // 6. CloseFile on the handle.
        send_ipc(fh, 0x0808u, {}, {});
        CHECK(resp_word(1) == 0u);
    }, std::chrono::milliseconds(2000));

    REQUIRE(finished);
}

TEST_CASE("romfs cache sidecar works in a non-ASCII cache folder") {
    const auto root = make_fs_test_root("romfs_cache_utf8");
    write_fs_test_file(root / "base" / "data" / "a.bin", "AAAA");

    const auto cache_dir = root / fab::path_from_utf8("Citt\xC3\xA0"); // "Città"
    CHECK(std::filesystem::create_directories(cache_dir));

    fab::hle::FsRoots roots{root / "base", {}, root / "savedata", root / "extdata", cache_dir / "romfs_en.bin"};

    CHECK(fab::hle::ensure_romfs_image(roots));
    CHECK(std::filesystem::is_regular_file(roots.romfs_image));

    std::filesystem::path sidecar = roots.romfs_image;
    sidecar += ".hash";
    CHECK(std::filesystem::is_regular_file(sidecar));

    // Second call must succeed and reuse the cached image + sidecar.
    const auto first_size = std::filesystem::file_size(roots.romfs_image);
    CHECK(fab::hle::ensure_romfs_image(roots));
    CHECK(std::filesystem::is_regular_file(roots.romfs_image));
    CHECK(std::filesystem::is_regular_file(sidecar));
    CHECK(std::filesystem::file_size(roots.romfs_image) == first_size);
}

TEST_CASE("romfs image: files and dirs are reachable through the hash tables") {
    const auto root = make_fs_test_root("romfs_hash_lookup");
    write_fs_test_file(root / "base" / "UI" / "font.g1t", "F");
    write_fs_test_file(root / "base" / "UI" / "other.g1t", "O");
    write_fs_test_file(root / "base" / "shaders" / "s.shbin", "S");
    write_fs_test_file(root / "base" / "top.bin", "T");

    const auto out = root / "romfs.bin";
    CHECK(fab::hle::build_romfs_image(root / "base", {}, out));

    std::vector<uint8_t> img;
    {
        std::ifstream f(out, std::ios::binary);
        REQUIRE(f.good());
        img.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
    REQUIRE(img.size() >= 0x28);

    const auto rd32 = [&](size_t o) -> uint32_t {
        if (o + 4 > img.size()) return 0xFFFFFFFFu;
        return static_cast<uint32_t>(img[o])
             | (static_cast<uint32_t>(img[o + 1]) << 8)
             | (static_cast<uint32_t>(img[o + 2]) << 16)
             | (static_cast<uint32_t>(img[o + 3]) << 24);
    };

    const uint32_t dir_table_off = rd32(0x04);
    const uint32_t dir_table_len = rd32(0x08);
    const uint32_t dir_meta_off  = rd32(0x0C);
    const uint32_t file_table_off = rd32(0x14);
    const uint32_t file_table_len = rd32(0x18);
    const uint32_t file_meta_off  = rd32(0x1C);

    REQUIRE(dir_table_len > 0u);
    REQUIRE((dir_table_len % 4u) == 0u);
    REQUIRE(file_table_len > 0u);
    REQUIRE((file_table_len % 4u) == 0u);

    const auto read_u16_name = [&](size_t base, size_t len_off, size_t name_off) -> std::u16string {
        const uint32_t nlen = rd32(base + len_off);
        if (nlen == 0xFFFFFFFFu || (nlen % 2u) != 0u) return {};
        std::u16string s;
        for (uint32_t i = 0; i < nlen / 2u; ++i) {
            const uint32_t lo = rd32(base + name_off + i * 2);
            if (lo == 0xFFFFFFFFu) return {};
            s.push_back(static_cast<char16_t>(lo & 0xFFFFu));
        }
        return s;
    };

    const auto find_dir_by_hash = [&](uint32_t parent_off, std::u16string name) -> uint32_t {
        const size_t bucket = fab::hle::romfs_path_hash(parent_off, name) % (dir_table_len / 4u);
        uint32_t entry = rd32(static_cast<size_t>(dir_table_off) + 4u * bucket);
        while (entry != 0xFFFFFFFFu) {
            const size_t base = static_cast<size_t>(dir_meta_off) + entry;
            if (rd32(base + 0x00) == parent_off) {
                const std::u16string n = read_u16_name(base, 0x14, 0x18);
                if (n == name) return entry;
            }
            entry = rd32(base + 0x10);
        }
        return 0xFFFFFFFFu;
    };

    const auto find_file_by_hash = [&](uint32_t parent_off, std::u16string name) -> uint32_t {
        const size_t bucket = fab::hle::romfs_path_hash(parent_off, name) % (file_table_len / 4u);
        uint32_t entry = rd32(static_cast<size_t>(file_table_off) + 4u * bucket);
        while (entry != 0xFFFFFFFFu) {
            const size_t base = static_cast<size_t>(file_meta_off) + entry;
            if (rd32(base + 0x00) == parent_off) {
                const std::u16string n = read_u16_name(base, 0x1C, 0x20);
                if (n == name) return entry;
            }
            entry = rd32(base + 0x18);
        }
        return 0xFFFFFFFFu;
    };

    const uint32_t ui      = find_dir_by_hash(0, u"UI");
    const uint32_t shaders = find_dir_by_hash(0, u"shaders");
    CHECK(ui != 0xFFFFFFFFu);
    CHECK(shaders != 0xFFFFFFFFu);

    if (ui != 0xFFFFFFFFu) {
        CHECK(find_file_by_hash(ui, u"font.g1t") != 0xFFFFFFFFu);
        CHECK(find_file_by_hash(ui, u"other.g1t") != 0xFFFFFFFFu);
    } else {
        FAIL("UI directory not reachable through the dir hash table");
    }

    if (shaders != 0xFFFFFFFFu) {
        CHECK(find_file_by_hash(shaders, u"s.shbin") != 0xFFFFFFFFu);
    } else {
        FAIL("shaders directory not reachable through the dir hash table");
    }

    CHECK(find_file_by_hash(0, u"top.bin") != 0xFFFFFFFFu);
    CHECK(find_file_by_hash(0, u"font.g1t") == 0xFFFFFFFFu);
}

TEST_CASE("romfs fingerprint carries the builder format version") {
    const std::string fp = fab::hle::romfs_fingerprint({});
    CHECK(fp.rfind("romfs-builder-v2\n", 0) == 0);
}

TEST_CASE("fs:USER real ABI: file write and read of 0x3000 bytes") {
    hle_setup();
    fab::hle::set_strict(false);
    const auto root = make_fs_test_root("abi_bigio");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", {}, root / "savedata", root / "extdata"});
    const uint32_t kBig = 0x00200000u;
    if (!fab::mem_is_mapped(kBig)) fab::mem_map(kBig, 0x8000u, true);
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("fs:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;
        // 1. FormatSaveData
        { const uint32_t r = send_ipc(port, 0x084Cu, {4u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}, {}); (void)r; CHECK(resp_word(1) == 0u); }
        // 2. OpenArchive SaveData
        uint32_t arch = 0;
        { std::vector<uint32_t> trans; put_static_desc(trans, 0u, kGuestStr, 0u); send_ipc(port, 0x080Cu, {4u, 1u, 0u}, trans); CHECK(resp_word(1) == 0u); if (resp_word(1) != 0u) return; arch = resp_word(2); CHECK(resp_word(3) == 0u); }
        // 3. OpenFile "a.bin" with create|write
        uint32_t fh = 0;
        { const char name[6] = {'a','.','b','i','n','\0'}; for (size_t i = 0; i < sizeof(name); ++i) MEM_WRITE8(kGuestStr + i, static_cast<uint8_t>(name[i])); std::vector<uint32_t> trans; put_static_desc(trans, 0u, kGuestStr, 6u); send_ipc(port, 0x0802u, {0u, arch, 0u, 3u, 6u, 0x6u, 0u}, trans); CHECK(resp_word(1) == 0u); if (resp_word(1) != 0u) return; CHECK(resp_word(2) == 0x10u); fh = resp_word(3); }
        if (fh == 0u) return;
        // 4. Fill scratch with a known pattern and write all 0x3000 bytes
        for (uint32_t i = 0; i < 0x3000u; ++i) MEM_WRITE8(kBig + i, static_cast<uint8_t>((i * 7u + 1u) & 0xFFu));
        { std::vector<uint32_t> trans; put_mapped_desc(trans, 1u, kBig, 0x3000u); send_ipc(fh, 0x0803u, {0u, 0u, 0x3000u, 0u}, trans); CHECK(resp_word(1) == 0u); if (resp_word(1) != 0u) return; CHECK(resp_word(2) == 0x3000u); }
        // 5. Read the whole file back into a second scratch region and verify contents
        { std::vector<uint32_t> trans; put_mapped_desc(trans, 2u, kBig + 0x4000u, 0x3000u); send_ipc(fh, 0x0802u, {0u, 0u, 0x3000u}, trans); CHECK(resp_word(1) == 0u); if (resp_word(1) != 0u) return; CHECK(resp_word(2) == 0x3000u);
          bool same = true; for (uint32_t i = 0; i < 0x3000u; ++i) { const uint8_t want = static_cast<uint8_t>((i * 7u + 1u) & 0xFFu); if (MEM_READ8(kBig + 0x4000u + i) != want) { same = false; break; } }
          CHECK(same); }
        // 6. Close
        send_ipc(fh, 0x0808u, {}, {});
    }, std::chrono::milliseconds(4000));
    CHECK(finished);
}

TEST_CASE("fs:USER real ABI: ControlArchive commit succeeds on an open archive and rejects a bad handle") {
    hle_setup();
    fab::hle::set_strict(false);
    const auto root = make_fs_test_root("abi_control");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", {}, root / "savedata", root / "extdata"});
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("fs:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;
        // FormatSaveData
        { const uint32_t r = send_ipc(port, 0x084Cu, {4u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}, {}); (void)r; CHECK(resp_word(1) == 0u); }
        // OpenArchive SaveData
        uint32_t arch = 0;
        { std::vector<uint32_t> trans; put_static_desc(trans, 0u, kGuestStr, 0u); send_ipc(port, 0x080Cu, {4u, 1u, 0u}, trans); CHECK(resp_word(1) == 0u); if (resp_word(1) != 0u) return; arch = resp_word(2); CHECK(resp_word(3) == 0u); }
        // ControlArchive: commit on the open archive handle
        { send_ipc(port, 0x080Du, {arch, 0u, 0u, 0u, 0u}, {}); CHECK(resp_word(1) == 0u); }
        // ControlArchive: bogus handle must be rejected
        { send_ipc(port, 0x080Du, {0x7FFFFFF0u, 0u, 0u, 0u, 0u}, {}); CHECK(resp_word(1) != 0u); }
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}
