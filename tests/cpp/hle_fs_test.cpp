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
