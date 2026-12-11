#include "hle/fs_archive.hpp"

#include <cstdint>
#include <exception>
#include <fstream>
#include <cstddef>
#include <system_error>
#include <cstdio>
#include <system_error>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace fab::hle {

std::optional<std::filesystem::path> safe_join(const std::filesystem::path& root, std::u16string_view guest_path)
{
    if (guest_path.empty())
        return root;

    for (const char16_t c : guest_path)
    {
        const auto u = static_cast<unsigned>(static_cast<uint8_t>(c));
        if (u < 0x20u || u > 0x7Eu)
            return std::nullopt;
    }

    if (guest_path.front() == u'/' || guest_path.front() == u'\\')
        return std::nullopt;

    std::filesystem::path result = root;
    std::size_t start = 0;

    while (start <= guest_path.size())
    {
        std::size_t end = start;
        while (end < guest_path.size() && guest_path[end] != u'/' && guest_path[end] != u'\\')
            ++end;

        const std::u16string_view component(guest_path.substr(start, end - start));

        if (component.empty())
            return std::nullopt;

        for (const char16_t c : component)
        {
            if (c == u':')
                return std::nullopt;
        }

        if (component == u"." || component == u"..")
            return std::nullopt;

        std::string ascii;
        ascii.reserve(component.size());
        for (const char16_t c : component)
            ascii.push_back(static_cast<char>(static_cast<uint8_t>(c)));

        result /= std::filesystem::path(ascii);

        start = end + 1;
    }

    return result;
}


namespace {
FsRoots g_fs_roots;
} // namespace

void install_fs(const FsRoots& roots) {
    g_fs_roots = roots;
}

const FsRoots& fs_roots() {
    return g_fs_roots;
}

std::optional<std::filesystem::path> resolve_romfs_file(
    const FsRoots& roots, std::u16string_view guest_path) {
    auto base = safe_join(roots.romfs, guest_path);
    if (!base.has_value()) {
        return std::nullopt;
    }

    if (!roots.romfs_overlay.empty()) {
        auto overlay = safe_join(roots.romfs_overlay, guest_path);
        if (overlay.has_value()) {
            std::error_code ec;
            const bool is_file = std::filesystem::is_regular_file(*overlay, ec) && !ec;
            if (is_file) {
                return overlay;
            }
        }
    }

    std::error_code ec;
    const bool is_file = std::filesystem::is_regular_file(*base, ec) && !ec;
    if (is_file) {
        return base;
    }

    return std::nullopt;
}

ArchiveKind archive_kind_for(uint32_t archive_id) {
    switch (archive_id) {
        case 0x00000003u:
        case 0x2345678Au:
            return ArchiveKind::RomFs;
        case 0x00000004u:
            return ArchiveKind::SaveData;
        case 0x00000006u:
            return ArchiveKind::ExtSaveData;
        default:
            return ArchiveKind::Unsupported;
    }
}

std::optional<std::filesystem::path> archive_root(const FsRoots& roots, ArchiveKind kind, uint64_t ext_id) {
    switch (kind) {
        case ArchiveKind::RomFs: {
            if (roots.romfs.empty()) {
                return std::nullopt;
            }
            return roots.romfs;
        }
        case ArchiveKind::SaveData: {
            if (roots.savedata.empty()) {
                return std::nullopt;
            }
            return roots.savedata;
        }
        case ArchiveKind::ExtSaveData: {
            if (roots.extdata.empty()) {
                return std::nullopt;
            }
            char buf[17];
            std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(ext_id));
            return roots.extdata / std::string(buf);
        }
        case ArchiveKind::Unsupported:
        default:
            return std::nullopt;
    }
}

uint32_t check_archive_open(ArchiveKind kind, const std::filesystem::path& root) noexcept
{
    std::error_code ec;
    if (std::filesystem::is_directory(root, ec)) {
        return 0u;
    }

    switch (kind) {
        case ArchiveKind::SaveData:
            return 0xC8A04554u;
        case ArchiveKind::ExtSaveData:
            return 0xC8A04478u;
        default:
            return 0xC8804478u;
    }
}

std::size_t host_read_file(const std::filesystem::path& file, uint64_t offset, uint8_t* dst, std::size_t size) noexcept
{
    try {
        if (dst == nullptr || size == 0u) {
            return 0u;
        }

        std::ifstream in(file, std::ios::binary);
        if (!in.is_open()) {
            return 0u;
        }

        in.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
        if (!in) {
            return 0u;
        }

        in.read(reinterpret_cast<char*>(dst), static_cast<std::streamsize>(size));

        const auto n = static_cast<std::size_t>(in.gcount());
        return (n > size) ? size : n;
    } catch (const std::exception&) {
        return 0u;
    } catch (...) {
        return 0u;
    }
}

bool host_write_file(const std::filesystem::path& file, uint64_t offset, const uint8_t* src, std::size_t size) noexcept
{
    try {
        if (src == nullptr && size != 0) return false;
        if (size == 0) return true;

        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec); // errors ignored on purpose

        if (!std::filesystem::exists(file, ec)) {
            std::ofstream create(file, std::ios::binary);
            create.close();
        }

        std::fstream f(file, std::ios::binary | std::ios::in | std::ios::out);
        if (!f.is_open()) return false;

        f.seekp(static_cast<std::streamoff>(offset), std::ios::beg);
        if (f.bad()) return false;

        f.write(reinterpret_cast<const char*>(src), static_cast<std::streamsize>(size));
        return f.good();
    } catch (const std::exception&) {
        return false;
    } catch (...) {
        return false;
    }
}

} // namespace fab::hle
