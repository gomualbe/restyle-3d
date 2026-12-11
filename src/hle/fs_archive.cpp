#include "hle/fs_archive.hpp"
#include "platform/utf8path.hpp"
#include "hle/fs_user.hpp"
#include "hle/service.hpp"

#include <cstdint>
#include <exception>
#include <fstream>
#include <cstddef>
#include <system_error>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace fab::hle {
std::optional<std::string> utf16_to_utf8(std::u16string_view in)
{
    std::string out;
    out.reserve(in.size());

    for (std::size_t i = 0; i < in.size(); ++i) {
        const uint32_t u = static_cast<uint32_t>(in[i]);

        if (u >= 0xD800u && u <= 0xDBFFu) {          // high surrogate
            if (i + 1 >= in.size()) return std::nullopt;
            const uint32_t lo = static_cast<uint32_t>(in[i + 1]);
            if (lo < 0xDC00u || lo > 0xDFFFu) return std::nullopt;
            ++i;
            const uint32_t cp = 0x10000u + ((u - 0xD800u) << 10) + (lo - 0xDC00u);

            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (u >= 0xDC00u && u <= 0xDFFFu) {   // unpaired low surrogate
            return std::nullopt;
        } else if (u < 0x80u) {
            out.push_back(static_cast<char>(u));
        } else if (u < 0x800u) {
            out.push_back(static_cast<char>(0xC0u | (u >> 6)));
            out.push_back(static_cast<char>(0x80u | (u & 0x3Fu)));
        } else {
            out.push_back(static_cast<char>(0xE0u | (u >> 12)));
            out.push_back(static_cast<char>(0x80u | ((u >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (u & 0x3Fu)));
        }
    }

    return out;
}


std::optional<std::filesystem::path> safe_join(const std::filesystem::path& root, std::u16string_view guest_path)
{
    if (guest_path.empty()) return root;
    const auto utf8 = utf16_to_utf8(guest_path);
    if (!utf8.has_value()) return std::nullopt;
    return safe_join_utf8(root, *utf8);
}


namespace {
FsRoots g_fs_roots;
} // namespace

void install_fs(const FsRoots& roots) {
    g_fs_roots = roots;
    register_service(make_fs_user_service());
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

std::optional<std::filesystem::path> safe_join_utf8(const std::filesystem::path& root,
                                                    std::string_view guest) {
    if (guest.empty()) {
        return root;
    }

    std::string_view rest = guest;
    if (!rest.empty() && rest.front() == '/') {
        rest.remove_prefix(1);  // strip exactly one leading '/'
    }

    if (rest.empty()) {
        return root;
    }

    // A backslash immediately after the optional stripped '/' is rejected.
    if (rest.front() == '\\') {
        return std::nullopt;
    }

    std::filesystem::path result = root;

    std::size_t pos = 0;
    while (pos <= rest.size()) {
        const std::size_t end = rest.find_first_of("/\\", pos);
        const std::string_view component =
            rest.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);

        if (component.empty() || component == "." || component == "..") {
            return std::nullopt;
        }

        for (const char c : component) {
            if (c == ':' || c == '\0') {
                return std::nullopt;
            }
        }

        result /= fab::path_from_utf8(std::string(component));

        if (end == std::string_view::npos) {
            break;
        }
        pos = end + 1;
    }

    return result;
}

std::optional<std::filesystem::path> resolve_romfs_utf8(const FsRoots& roots,
                                                        std::string_view guest) {
    const std::optional<std::filesystem::path> base_opt = safe_join_utf8(roots.romfs, guest);
    if (!base_opt.has_value()) {
        return std::nullopt;
    }

    if (!roots.romfs_overlay.empty()) {
        const std::optional<std::filesystem::path> overlay_opt =
            safe_join_utf8(roots.romfs_overlay, guest);
        if (overlay_opt.has_value()) {
            std::error_code ec;
            if (std::filesystem::is_regular_file(*overlay_opt, ec) && !ec) {
                return overlay_opt;
            }
        }
    }

    std::error_code ec;
    if (std::filesystem::is_regular_file(*base_opt, ec) && !ec) {
        return base_opt;
    }

    return std::nullopt;
}

} // namespace fab::hle
