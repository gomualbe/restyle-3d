#include "doctest/doctest.h"

#include <filesystem>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <system_error>
#include <optional>
#include <string>

#include "hle/fs_archive.hpp"
#include "platform/utf8path.hpp"

#include <chrono>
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
    CHECK(!safe_join(root, u"/x").has_value());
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

static void set_static_buf(uint32_t id, uint32_t addr, uint32_t size) {
  const uint32_t base = kTls + 0x180u + 8u * id;
  write_guest_word(base, (size << 14) | (id << 10) | 0x2u);
  write_guest_word(base + 4u, addr);
}

static void put_u16_ascii(uint32_t addr, const std::string& s) {
  for (std::size_t i = 0; i < s.size(); ++i) {
    MEM_WRITE16(addr + 2u * static_cast<uint32_t>(i),
                static_cast<uint16_t>(static_cast<unsigned char>(s[i])));
  }
  MEM_WRITE16(addr + 2u * static_cast<uint32_t>(s.size()), 0);
}

TEST_CASE("fs:USER archive and file round trip over IPC") {
    hle_setup();
    const auto root = make_fs_test_root("ipc_roundtrip");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", {}, root / "savedata", root / "extdata"});
    bool finished = run_as_driver(
        [&](fab::kern::KThread* /*thread*/) {
            auto fs = fab::hle::find_service("fs:USER");
            CHECK(fs != nullptr);
            if (!fs) return;
            {
                fab::hle::IpcRequest req{};
                req.cmd_id = 0x084C0242u;
                req.normal = {0u, 0u, 0u};
                fab::hle::IpcResponse r(req.cmd_id);
                fs->handle(req, r);
                CHECK(r.result() == 0u);
            }
            uint32_t arch = 0u;
            {
                fab::hle::IpcRequest req{};
                req.cmd_id = 0x080C00C2u;
                req.normal = {4u, 0u, 0u};
                fab::hle::IpcResponse r(req.cmd_id);
                fs->handle(req, r);
                CHECK(r.result() == 0u);
                CHECK(r.copy_handles().size() == 1u);
                if (r.copy_handles().size() != 1u) return;
                arch = r.copy_handles()[0];
            }
            std::shared_ptr<fab::hle::Service> file;
            uint32_t fh = 0u;
            {
                put_u16_ascii(kGuestStr, "a.bin");
                set_static_buf(0, kGuestStr, 10);
                fab::hle::IpcRequest req{};
                req.cmd_id = 0x080201C2u;
                req.normal = {0u, 5u, 0x6u, 0u};
                req.handles = {arch};
                fab::hle::IpcResponse r(req.cmd_id);
                fs->handle(req, r);
                CHECK(r.result() == 0u);
                CHECK(r.copy_handles().size() == 1u);
                if (r.copy_handles().size() != 1u) return;
                fh = r.copy_handles()[0];
            }
            {
                file = std::dynamic_pointer_cast<fab::hle::Service>(fab::kern::process_handle_table().get(fh));
                CHECK(file != nullptr);
                if (!file) return;
                const char data[4] = {'A', 'B', 'C', 'D'};
                for (uint32_t i = 0; i < 4u; ++i) MEM_WRITE8(kGuestStr + 0x100u + i, static_cast<uint8_t>(data[i]));
                set_static_buf(0, kGuestStr + 0x100u, 4);
                fab::hle::IpcRequest req{};
                req.cmd_id = 0x08030102u;
                req.normal = {0u, 0u, 4u, 0u};
                fab::hle::IpcResponse r(req.cmd_id);
                file->handle(req, r);
                CHECK(r.result() == 0u);
                CHECK(!r.values().empty());
                if (r.values().empty()) return;
                CHECK(r.values()[0] == 4u);
            }
            {
                set_static_buf(0, kGuestStr + 0x200u, 8);
                fab::hle::IpcRequest req{};
                req.cmd_id = 0x080200C2u;
                req.normal = {2u, 0u, 2u};
                fab::hle::IpcResponse r(req.cmd_id);
                file->handle(req, r);
                CHECK(r.result() == 0u);
                CHECK(!r.values().empty());
                if (r.values().empty()) return;
                CHECK(r.values()[0] == 2u);
                CHECK(MEM_READ8(kGuestStr + 0x200u) == static_cast<uint8_t>('C'));
                CHECK(MEM_READ8(kGuestStr + 0x201u) == static_cast<uint8_t>('D'));
            }
            {
                fab::hle::IpcRequest req{};
                req.cmd_id = 0x08080000u;
                fab::hle::IpcResponse r(req.cmd_id);
                file->handle(req, r);
                CHECK(r.result() == 0u);
            }
            {
                fab::hle::IpcRequest req{};
                req.cmd_id = 0x080E0080u;
                req.handles = {arch};
                fab::hle::IpcResponse r(req.cmd_id);
                fs->handle(req, r);
                CHECK(r.result() == 0u);
            }
            CHECK(std::filesystem::file_size(root / "savedata" / "a.bin") == 4u);
        },
        std::chrono::milliseconds(2000));
    REQUIRE(finished);
}

TEST_CASE("fs:USER directory read returns entry name")
{
    hle_setup();
    const auto root = make_fs_test_root("ipc_dirread");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", {}, root / "savedata", root / "extdata"});

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        auto fs = fab::hle::find_service("fs:USER");
        CHECK(fs != nullptr);
        if (fs == nullptr) return;

        write_fs_test_file(root / "savedata" / "x.bin", "12345");
        write_fs_test_file(root / "savedata" / "sub" / "y.bin", "ab");

        // FormatSaveData
        {
            fab::hle::IpcRequest req{};
            req.cmd_id = 0x084C0242u;
            req.normal = {0u, 0u, 0u};
            fab::hle::IpcResponse r(req.cmd_id);
            fs->handle(req, r);
            CHECK(r.result() == 0u);
        }

        // OpenArchive
        uint32_t arch = 0;
        {
            fab::hle::IpcRequest req{};
            req.cmd_id = 0x080C00C2u;
            req.normal = {4u, 0u, 0u};
            fab::hle::IpcResponse r(req.cmd_id);
            fs->handle(req, r);
            CHECK(r.result() == 0u);
            if (r.copy_handles().size() != 1) return;
            arch = r.copy_handles()[0];
        }

        // OpenDirectory("sub")
        uint32_t dh = 0;
        {
            put_u16_ascii(kGuestStr, "sub");
            set_static_buf(0, kGuestStr, 6);
            fab::hle::IpcRequest req{};
            req.cmd_id = 0x080B0102u;
            req.normal = {0u, 0u, 0u, 0u};
            req.handles = {arch};
            fab::hle::IpcResponse r(req.cmd_id);
            fs->handle(req, r);
            CHECK(r.result() == 0u);
            if (r.copy_handles().size() != 1) return;
            dh = r.copy_handles()[0];
        }

        auto dir = std::dynamic_pointer_cast<fab::hle::Service>(fab::kern::process_handle_table().get(dh));
        CHECK(dir != nullptr);
        if (dir == nullptr) return;

        // ReadDirectoryEntry
        {
            set_static_buf(0, kGuestStr + 0x300u, 0x228u * 4u);
            fab::hle::IpcRequest req{};
            req.cmd_id = 0x08010042u;
            req.normal = {4u};
            fab::hle::IpcResponse r(req.cmd_id);
            dir->handle(req, r);
            CHECK(r.result() == 0u);
            if (r.values().empty()) return;
            CHECK(r.values()[0] == 1u);

            std::string name;
            for (uint32_t i = 0; i < 5u; ++i) {
                const uint16_t u = static_cast<uint16_t>(MEM_READ16(kGuestStr + 0x300u + i * 2u));
                name.push_back(static_cast<char>(static_cast<uint8_t>(u & 0xFFu)));
            }
            CHECK(name == "y.bin");
            CHECK(MEM_READ8(kGuestStr + 0x300u + 0x21Au) == 0u);
        }

        // CloseDirectory
        {
            fab::hle::IpcRequest req{};
            req.cmd_id = 0x08020000u;
            fab::hle::IpcResponse r(req.cmd_id);
            dir->handle(req, r);
            CHECK(r.result() == 0u);
        }

        // CloseArchive
        {
            fab::hle::IpcRequest req{};
            req.cmd_id = 0x080E0080u;
            req.handles = {arch};
            fab::hle::IpcResponse r(req.cmd_id);
            fs->handle(req, r);
            CHECK(r.result() == 0u);
        }
    }, std::chrono::milliseconds(2000));

    REQUIRE(finished);
}

TEST_CASE("fs:USER ExtSaveData create then open") {
    hle_setup();
    const auto root = make_fs_test_root("ipc_ext");
    fab::hle::install_fs(fab::hle::FsRoots{root / "romfs", {}, root / "savedata", root / "extdata"});

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        auto fs = fab::hle::find_service("fs:USER");
        CHECK(fs != nullptr);
        if (fs == nullptr) return;

        // OpenArchive ExtSaveData before creation -> not found
        {
            fab::hle::IpcRequest req{};
            req.cmd_id = 0x080C00C2u;
            req.normal = {6u, 0u, 0u, 0x1234u, 0u};
            fab::hle::IpcResponse r(req.cmd_id);
            fs->handle(req, r);
            CHECK(r.result() == 0xC8A04478u);
        }

        // CreateExtSaveData
        {
            fab::hle::IpcRequest req{};
            req.cmd_id = 0x08510242u;
            req.normal = {0x1234u, 0u};
            fab::hle::IpcResponse r(req.cmd_id);
            fs->handle(req, r);
            CHECK(r.result() == 0u);
        }

        // Host folder created
        CHECK(std::filesystem::is_directory(root / "extdata" / "0000000000001234"));

        // OpenArchive again -> archive handle
        uint32_t ext = 0u;
        {
            fab::hle::IpcRequest req{};
            req.cmd_id = 0x080C00C2u;
            req.normal = {6u, 0u, 0u, 0x1234u, 0u};
            fab::hle::IpcResponse r(req.cmd_id);
            fs->handle(req, r);
            CHECK(r.result() == 0u);
            CHECK(r.copy_handles().size() == 1u);
            if (r.copy_handles().size() != 1u) return;
            ext = r.copy_handles()[0];
        }

        // CloseArchive
        {
            fab::hle::IpcRequest req{};
            req.cmd_id = 0x080E0080u;
            req.handles = {ext};
            fab::hle::IpcResponse r(req.cmd_id);
            fs->handle(req, r);
            CHECK(r.result() == 0u);
        }
    }, std::chrono::milliseconds(2000));

    REQUIRE(finished);
}
