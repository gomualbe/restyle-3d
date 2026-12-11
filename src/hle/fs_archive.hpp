#ifndef FABSTYLE_HLE_FS_ARCHIVE_HPP
#define FABSTYLE_HLE_FS_ARCHIVE_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <filesystem>
#include <optional>
#include <string_view>

namespace fab::hle {

struct FsRoots {
    std::filesystem::path romfs;
    std::filesystem::path romfs_overlay;  // empty means no overlay
    std::filesystem::path savedata;
    std::filesystem::path extdata;
    std::filesystem::path romfs_image;  // cached level-3 RomFS image (empty = none)
};

// Returns nullopt for "..", ".", empty components, ":", embedded NUL, or a backslash after the optional leading "/". One leading "/" is stripped.
std::optional<std::string> utf16_to_utf8(std::u16string_view in);

std::u16string utf8_to_utf16(const std::string& in);

std::optional<std::filesystem::path> safe_join_utf8(const std::filesystem::path& root, std::string_view guest);
std::optional<std::filesystem::path> resolve_romfs_utf8(const FsRoots& roots, std::string_view guest);

std::optional<std::filesystem::path> safe_join(const std::filesystem::path& root,
                                               std::u16string_view guest_path);

std::optional<std::filesystem::path> resolve_romfs_file(const FsRoots& roots, std::u16string_view guest_path);

enum class ArchiveKind { RomFs, SaveData, ExtSaveData, Unsupported };
ArchiveKind archive_kind_for(uint32_t archive_id);
std::optional<std::filesystem::path> archive_root(const FsRoots& roots, ArchiveKind kind, uint64_t ext_id);

uint32_t check_archive_open(ArchiveKind kind, const std::filesystem::path& root) noexcept;

std::size_t host_read_file(const std::filesystem::path& file, uint64_t offset, uint8_t* dst, std::size_t size) noexcept;

bool host_write_file(const std::filesystem::path& file, uint64_t offset, const uint8_t* src, std::size_t size) noexcept;

void install_fs(const FsRoots& roots);

const FsRoots& fs_roots();

}  // namespace fab::hle

#endif  // FABSTYLE_HLE_FS_ARCHIVE_HPP
