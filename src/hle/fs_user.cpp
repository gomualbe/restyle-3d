#include "hle/fs_user.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "fabstyle/mem.h"
#include "hle/fs_archive.hpp"
#include "hle/ipc.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/objects.hpp"

namespace fab {
namespace hle {

namespace {

class ArchiveObject final : public Service {
public:
    explicit ArchiveObject(ArchiveKind kind, std::filesystem::path root, uint64_t ext_id);

    ArchiveKind kind() const { return kind_; }
    const std::filesystem::path& root() const { return root_; }
    uint64_t ext_id() const { return ext_id_; }

    bool has_command(uint32_t cmd_id) const override { return false; }
    void handle(const IpcRequest& req, IpcResponse& resp) override {}

private:
    ArchiveKind kind_;
    std::filesystem::path root_;
    uint64_t ext_id_;
};

class FileSession final : public Service {
public:
    explicit FileSession(std::filesystem::path path, bool writable);

    bool has_command(uint32_t cmd_id) const override;
    void handle(const IpcRequest& req, IpcResponse& resp) override;

private:
    std::filesystem::path path_;
    bool writable_;
};

class DirSession final : public Service {
public:
    explicit DirSession(std::filesystem::path path);

    bool has_command(uint32_t cmd_id) const override;
    void handle(const IpcRequest& req, IpcResponse& resp) override;

private:
    std::filesystem::path path_;
    std::vector<std::filesystem::path> entries_;
    size_t cursor_ = 0;
};

class FsUserService final : public Service {
public:
    FsUserService();

    bool has_command(uint32_t cmd_id) const override;
    void handle(const IpcRequest& req, IpcResponse& resp) override;
};

ArchiveObject::ArchiveObject(ArchiveKind kind, std::filesystem::path root, uint64_t ext_id)
    : Service("fs:archive"), kind_(kind), root_(std::move(root)), ext_id_(ext_id) {}

FileSession::FileSession(std::filesystem::path path, bool writable)
    : Service("fs:file"),
      path_(std::move(path)),
      writable_(writable) {}

FsUserService::FsUserService() : Service("fs:USER") {}


DirSession::DirSession(std::filesystem::path path)
    : Service("fs:dir"), path_(std::move(path)) {
    std::error_code ec;
    std::filesystem::directory_iterator it(path_, ec);
    if (ec) return;

    const std::filesystem::directory_iterator end;
    for (; it != end; it.increment(ec)) {
        if (ec) break;
        entries_.push_back(it->path());
    }
}


const IpcRequest::Buf* find_static_buf(const IpcRequest& req, int id)
{
    for (const auto& buf : req.buffers) {
        if (buf.kind == id && buf.kind < 0x100) {
            return &buf;
        }
    }
    return nullptr;
}


const IpcRequest::Buf* find_mapped_buf(const IpcRequest& req, int perm)
{
    for (const auto& buf : req.buffers) {
        if (buf.kind == 0x100 + perm) {
            return &buf;
        }
    }
    return nullptr;
}


std::optional<std::vector<uint8_t>> read_guest_bytes(uint32_t addr, uint32_t size) {
    if (size > 0x1000) return std::nullopt;
    std::vector<uint8_t> out(size);
    for (uint32_t i = 0; i < size; ++i) {
        out[i] = static_cast<uint8_t>(MEM_READ8(addr + i));
    }
    return out;
}


std::optional<std::string> decode_lowpath(const IpcRequest& req, int static_id, uint32_t path_type) {
    if (path_type == 1) return std::string();

    const auto* buf = find_static_buf(req, static_id);
    if (buf == nullptr) return std::nullopt;

    auto bytes = read_guest_bytes(buf->addr, path_type == 4 ? buf->size & ~1u : buf->size);
    if (!bytes) return std::nullopt;

    switch (path_type) {
        case 2:
            return std::string(bytes->begin(), bytes->end());
        case 3: {
            std::string s;
            for (uint8_t b : *bytes) {
                if (b == 0) break;
                s.push_back(static_cast<char>(b));
            }
            return s;
        }
        case 4: {
            std::u16string units;
            for (size_t i = 0; i + 1 < bytes->size(); i += 2) {
                uint32_t unit = static_cast<uint32_t>((*bytes)[i]) |
                                (static_cast<uint32_t>((*bytes)[i + 1]) << 8);
                if (unit == 0) break;
                units.push_back(static_cast<char16_t>(unit));
            }
            return utf16_to_utf8(units);
        }
        default:
            return std::nullopt;
    }
}


std::shared_ptr<ArchiveObject> archive_from_words(uint32_t lo, uint32_t hi)
{
    if (hi != 0) return nullptr;
    return std::dynamic_pointer_cast<ArchiveObject>(fab::kern::process_handle_table().get(lo));
}


void open_archive_cmd(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 3) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const ArchiveKind kind = archive_kind_for(req.normal[0]);
    if (kind == ArchiveKind::Unsupported) {
        resp.set_result(0xC8804478u);
        return;
    }

    auto lowpath = decode_lowpath(req, 0, req.normal[1]);
    if (!lowpath) {
        resp.set_result(0xD900182Fu);
        return;
    }

    uint64_t ext_id = 0;
    if (kind == ArchiveKind::ExtSaveData) {
        const std::string& path = *lowpath;
        if (path.size() < 12) {
            resp.set_result(0xD900182Fu);
            return;
        }

        auto read_u32 = [&path](size_t off) -> uint32_t {
            const auto* p = reinterpret_cast<const unsigned char*>(path.data()) + off;
            return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                   (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
        };

        const uint32_t lo = read_u32(4);
        const uint32_t hi = read_u32(8);
        ext_id = static_cast<uint64_t>(lo) | (static_cast<uint64_t>(hi) << 32);
    }

    auto root = archive_root(fs_roots(), kind, ext_id);
    if (!root) {
        resp.set_result(0xC8804478u);
        return;
    }

    const uint32_t result = check_archive_open(kind, *root);
    if (result != 0) {
        resp.set_result(result);
        return;
    }

    auto obj = std::make_shared<ArchiveObject>(kind, *root, ext_id);
    const uint32_t h = fab::kern::process_handle_table().add(obj);
    resp.set_result(0u);
    resp.add_value(h);
    resp.add_value(0u);
}


void open_file_cmd(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 7u) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto archive = archive_from_words(req.normal[1], req.normal[2]);
    if (!archive) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    auto guest = decode_lowpath(req, 0, req.normal[3]);
    if (!guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t flags = req.normal[5];
    const bool writable = (flags & 0x2u) != 0u;
    const bool create = (flags & 0x4u) != 0u;

    std::optional<std::filesystem::path> p;

    if (archive->kind() == ArchiveKind::RomFs) {
        if (writable || create) {
            resp.set_result(0xC8A0D000u);
            return;
        }
        p = resolve_romfs_utf8(fs_roots(), *guest);
        if (!p) {
            resp.set_result(0xC8804464u);
            return;
        }
    } else {
        p = safe_join_utf8(archive->root(), *guest);
        if (!p) {
            resp.set_result(0xD900182Fu);
            return;
        }

        std::error_code ec;
        if (ec || !std::filesystem::is_regular_file(*p, ec)) {
            if (!create) {
                resp.set_result(0xC8804464u);
                return;
            }

            std::error_code ec2;
            std::filesystem::create_directories((*p).parent_path(), ec2);

            std::ofstream out(*p, std::ios::binary);
            if (!out.is_open()) {
                resp.set_result(0xC8A0D000u);
                return;
            }
        }
    }

    auto session = std::make_shared<FileSession>(*p, writable && archive->kind() != ArchiveKind::RomFs);
    const uint32_t h = fab::kern::process_handle_table().add(session);
    resp.set_result(0u);
    resp.add_move_handle(h);
}


void open_directory_cmd(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 4) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto archive = archive_from_words(req.normal[1], req.normal[2]);
    if (!archive) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    auto guest = decode_lowpath(req, 0, req.normal[3]);
    if (!guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto p = safe_join_utf8(archive->root(), *guest);
    if (!p) {
        resp.set_result(0xD900182Fu);
        return;
    }

    std::error_code ec;
    if (!std::filesystem::is_directory(*p, ec) || ec) {
        resp.set_result(0xC8804464u);
        return;
    }

    auto session = std::make_shared<DirSession>(*p);
    const uint32_t h = fab::kern::process_handle_table().add(session);
    resp.set_result(0u);
    resp.add_move_handle(h);
}


void fs_delete_cmd(const IpcRequest& req, IpcResponse& resp, bool directory) {
    if (req.normal.size() < 4) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto archive = archive_from_words(req.normal[1], req.normal[2]);
    if (!archive) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    auto guest = decode_lowpath(req, 0, req.normal[3]);
    if (!guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto p = safe_join_utf8(archive->root(), *guest);
    if (!p) {
        resp.set_result(0xD900182Fu);
        return;
    }

    std::error_code ec;
    const bool kind_ok = directory ? std::filesystem::is_directory(*p, ec)
                                   : std::filesystem::is_regular_file(*p, ec);
    if (!kind_ok || ec) {
        resp.set_result(0xC8804464u);
        return;
    }

    if (directory) {
        const bool empty = std::filesystem::is_empty(*p, ec);
        if (!empty || ec) {
            resp.set_result(0xC8A0D000u);
            return;
        }
        std::filesystem::remove(*p, ec);
    } else {
        std::filesystem::remove(*p, ec);
    }

    if (ec) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    resp.set_result(0u);
}


void fs_rename_cmd(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 8u) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto src_arc = archive_from_words(req.normal[1], req.normal[2]);
    auto dst_arc = archive_from_words(req.normal[5], req.normal[6]);
    if (!src_arc || !dst_arc) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    auto src_guest = decode_lowpath(req, 1, req.normal[3]);
    auto dst_guest = decode_lowpath(req, 2, req.normal[7]);
    if (!src_guest || !dst_guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto src = safe_join_utf8(src_arc->root(), *src_guest);
    auto dst = safe_join_utf8(dst_arc->root(), *dst_guest);
    if (!src || !dst) {
        resp.set_result(0xD900182Fu);
        return;
    }

    std::error_code ec;
    const bool src_exists = std::filesystem::exists(*src, ec);
    if (ec || !src_exists) {
        resp.set_result(0xC8804464u);
        return;
    }

    const std::filesystem::path dst_parent = dst->parent_path();
    const bool parent_ok = std::filesystem::exists(dst_parent, ec);
    if (ec || !parent_ok) {
        resp.set_result(0xC8804464u);
        return;
    }

    std::filesystem::rename(*src, *dst, ec);
    if (ec) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    resp.set_result(0u);
}


void fs_create_file_cmd(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 8) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto archive = archive_from_words(req.normal[1], req.normal[2]);
    if (!archive) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    auto guest = decode_lowpath(req, 0, req.normal[3]);
    if (!guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto p = safe_join_utf8(archive->root(), *guest);
    if (!p) {
        resp.set_result(0xD900182Fu);
        return;
    }

    std::error_code ec;
    if (std::filesystem::exists(*p, ec) && !ec) {
        resp.set_result(0xC82044BEu);
        return;
    }

    const uint64_t size = (static_cast<uint64_t>(req.normal[7]) << 32) | req.normal[6];

    if (!std::filesystem::is_directory((*p).parent_path(), ec) || ec) {
        resp.set_result(0xC8804464u);
        return;
    }

    std::ofstream out(*p, std::ios::binary);
    if (!out.is_open()) {
        resp.set_result(0xC8A0D000u);
        return;
    }
    out.close();

    std::filesystem::resize_file(*p, static_cast<std::uintmax_t>(size), ec);
    if (ec) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    resp.set_result(0u);
}


void fs_create_dir_cmd(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 6) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto archive = archive_from_words(req.normal[1], req.normal[2]);
    if (!archive) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    auto guest = decode_lowpath(req, 0, req.normal[3]);
    if (!guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto p = safe_join_utf8(archive->root(), *guest);
    if (!p) {
        resp.set_result(0xD900182Fu);
        return;
    }

    std::error_code ec;
    if (std::filesystem::exists(*p, ec) && !ec) {
        resp.set_result(0xC82044B9u);
        return;
    }

    std::filesystem::create_directory(*p, ec);
    if (ec) {
        resp.set_result(0xC8804464u);
        return;
    }

    resp.set_result(0u);
}


void fs_format_archive_cmd(const IpcRequest& req, IpcResponse& resp, bool ext) {
    std::optional<std::filesystem::path> root;

    if (!ext) {
        root = archive_root(fs_roots(), ArchiveKind::SaveData, 0);
    } else {
        if (req.normal.size() < 3) {
            resp.set_result(0xD900182Fu);
            return;
        }

        const uint64_t id = static_cast<uint64_t>(req.normal[1]) |
                            (static_cast<uint64_t>(req.normal[2]) << 32);
        root = archive_root(fs_roots(), ArchiveKind::ExtSaveData, id);
    }

    if (!root.has_value()) {
        resp.set_result(0xC8804478u);
        return;
    }

    std::error_code ec;
    std::filesystem::create_directories(*root, ec);
    if (ec) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    resp.set_result(0u);
}


bool write_guest_bytes(uint32_t addr, const uint8_t* src, uint32_t size)
{
    if (size == 0u)
        return true;
    if (src == nullptr)
        return false;

    for (uint32_t i = 0u; i < size; ++i)
        MEM_WRITE8(addr + i, src[i]);

    return true;
}


void file_read_cmd(const std::filesystem::path& file, const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 3) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint64_t offset = (static_cast<uint64_t>(req.normal[1]) << 32) | req.normal[0];
    const uint32_t want   = req.normal[2];

    const auto* buf = find_mapped_buf(req, 2);
    if (buf == nullptr) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t n = want < buf->size ? want : buf->size;

    std::vector<uint8_t> tmp(n);
    const std::size_t got = n == 0 ? 0 : host_read_file(file, offset, tmp.data(), n);

    if (got > 0 && !write_guest_bytes(buf->addr, tmp.data(), static_cast<uint32_t>(got))) {
        resp.set_result(0xD900182Fu);
        return;
    }

    resp.set_result(0u);
    resp.add_value(static_cast<uint32_t>(got));
}


void file_write_cmd(const std::filesystem::path& file, bool writable, const IpcRequest& req, IpcResponse& resp)
{
    if (!writable) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    if (req.normal.size() < 3) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint64_t offset = (static_cast<uint64_t>(req.normal[1]) << 32) | req.normal[0];
    const uint32_t want   = req.normal[2];

    const auto* buf = find_mapped_buf(req, 1);
    if (buf == nullptr) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t n = want < buf->size ? want : buf->size;
    if (n == 0) {
        resp.set_result(0u);
        resp.add_value(0u);
        return;
    }

    auto bytes = read_guest_bytes(buf->addr, n);
    if (!bytes) {
        resp.set_result(0xD900182Fu);
        return;
    }

    if (!host_write_file(file, offset, bytes->data(), bytes->size())) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    resp.set_result(0u);
    resp.add_value(static_cast<uint32_t>(bytes->size()));
}


void file_get_size_cmd(const std::filesystem::path& file, IpcResponse& resp)
{
    std::error_code ec;
    const auto sz = std::filesystem::file_size(file, ec);
    if (ec) {
        resp.set_result(0xC8804464u);
        return;
    }
    resp.set_result(0u);
    resp.add_value(static_cast<uint32_t>(sz & 0xFFFFFFFFu));
    resp.add_value(static_cast<uint32_t>(static_cast<std::uint64_t>(sz) >> 32));
}


void file_set_size_cmd(const std::filesystem::path& file, bool writable, const IpcRequest& req, IpcResponse& resp)
{
    if (!writable) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    if (req.normal.size() < 2) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint64_t new_size = (static_cast<uint64_t>(req.normal[1]) << 32) | req.normal[0];

    std::error_code ec;
    std::filesystem::resize_file(file, static_cast<std::uintmax_t>(new_size), ec);

    if (ec) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    resp.set_result(0u);
}


std::u16string utf8_to_utf16(const std::string& in)
{
    static const char16_t kReplacement = u'\xFFFD';
    std::u16string out;
    out.reserve(in.size());

    const unsigned char* p = reinterpret_cast<const unsigned char*>(in.data());
    const std::size_t n = in.size();
    std::size_t i = 0;

    auto append_cp = [&](std::uint32_t cp) {
        if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char16_t>(cp));
        } else {
            const std::uint32_t v = cp - 0x10000u;
            out.push_back(static_cast<char16_t>(0xD800u + (v >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00u + (v & 0x3FFu)));
        }
    };

    while (i < n) {
        const std::uint32_t b0 = p[i];

        if (b0 <= 0x7Fu) {                       // ASCII
            append_cp(b0);
            ++i;
            continue;
        }

        std::size_t len = 0;
        std::uint32_t cp = 0;
        bool valid = true;

        if (b0 >= 0xC2u && b0 <= 0xDFu) {        // 2 bytes
            len = 2;
            cp = b0 & 0x1Fu;
        } else if (b0 >= 0xE0u && b0 <= 0xEFu) { // 3 bytes
            len = 3;
            cp = b0 & 0x0Fu;
        } else if (b0 >= 0xF0u && b0 <= 0xF4u) { // 4 bytes
            len = 4;
            cp = b0 & 0x07u;
        } else {                                 // continuation or 0xC0/0xC1/0xF5+
            out.push_back(kReplacement);
            ++i;
            continue;
        }

        if (i + len > n) {                       // truncated at end of input
            out.push_back(kReplacement);
            break;
        }

        for (std::size_t k = 1; k < len; ++k) {
            const std::uint32_t b = p[i + k];
            if ((b & 0xC0u) != 0x80u) { valid = false; break; }
            cp = (cp << 6) | (b & 0x3Fu);
        }

        if (!valid) {                            // bad continuation byte(s)
            out.push_back(kReplacement);
            ++i;
            continue;
        }

        // Reject overlong forms, surrogates and out-of-range code points.
        const bool ok =
            (len == 2 && cp >= 0x80u) ||
            (len == 3 && !(cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu))) ||
            (len == 4 && cp >= 0x10000u && cp <= 0x10FFFFu);

        if (!ok) {
            out.push_back(kReplacement);
        } else {
            append_cp(cp);
        }
        i += len;
    }

    return out;
}


void dir_read_cmd(const std::vector<std::filesystem::path>& entries, std::size_t& cursor, const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.empty()) {
        resp.set_result(0xD900182Fu);
        return;
    }
    const auto* buf = find_mapped_buf(req, 2);
    if (buf == nullptr) {
        resp.set_result(0xD900182Fu);
        return;
    }
    if (cursor > entries.size()) cursor = entries.size();
    const std::size_t remaining = entries.size() - cursor;
    const std::uint32_t capacity = static_cast<std::uint32_t>(buf->size / 0x228u);
    std::uint32_t count = req.normal[0];
    if (static_cast<std::size_t>(count) > remaining) count = static_cast<std::uint32_t>(remaining);
    if (count > capacity) count = capacity;
    for (std::uint32_t k = 0; k < count; ++k) {
        const std::filesystem::path& p = entries[cursor + k];
        const uint32_t base = buf->addr + static_cast<uint32_t>(k * 0x228u);
        for (std::size_t i = 0; i < 0x228u / 8u; ++i) {
            MEM_WRITE64(base + static_cast<std::uint32_t>(i * 8u), std::uint64_t{0});
        }
        const std::u16string name = utf8_to_utf16(p.filename().u8string());
        std::size_t nlen = name.size();
        if (nlen > 0x105u - 1u) nlen = 0x105u - 1u;
        for (std::size_t i = 0; i < nlen; ++i) {
            MEM_WRITE16(base + static_cast<std::uint32_t>(2u * i), static_cast<std::uint16_t>(name[i]));
        }
        MEM_WRITE16(base + static_cast<std::uint32_t>(2u * nlen), std::uint16_t{0});
        const std::string fn = p.filename().u8string();
        const std::size_t dot = fn.find_last_of('.');
        const std::string stem = (dot == std::string::npos) ? fn : fn.substr(0, dot);
        const std::string ext  = (dot == std::string::npos) ? std::string() : fn.substr(dot + 1);
        auto keep_upper = [](const std::string& s, std::size_t max_len) {
            std::string out;
            for (char c : s) {
                const unsigned char u = static_cast<unsigned char>(c);
                if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9')) {
                    out.push_back((u >= 'a' && u <= 'z') ? static_cast<char>(u - 32) : static_cast<char>(u));
                }
                if (out.size() == max_len) break;
            }
            return out;
        };
        const std::string short_name = keep_upper(stem, 8);
        for (std::size_t i = 0; i < short_name.size(); ++i) {
            MEM_WRITE8(base + 0x20Cu + static_cast<std::uint32_t>(i), static_cast<std::uint8_t>(short_name[i]));
        }
        const std::string short_ext = keep_upper(ext, 3);
        for (std::size_t i = 0; i < short_ext.size(); ++i) {
            MEM_WRITE8(base + 0x216u + static_cast<std::uint32_t>(i), static_cast<std::uint8_t>(short_ext[i]));
        }
        MEM_WRITE8(base + 0x21Au, std::uint8_t{1});
        std::error_code ec;
        const bool dir = std::filesystem::is_directory(p, ec) && !ec;
        MEM_WRITE8(base + 0x21Cu, static_cast<std::uint8_t>(dir ? 1 : 0));
        if (!dir) {
            std::error_code sec;
            const std::uint64_t size = static_cast<std::uint64_t>(std::filesystem::file_size(p, sec));
            MEM_WRITE64(base + 0x220u, dir ? std::uint64_t{0} : (sec ? std::uint64_t{0} : size));
        } else {
            MEM_WRITE64(base + 0x220u, std::uint64_t{0});
        }
    }
    cursor += count;
    resp.set_result(0u);
    resp.add_value(static_cast<std::uint32_t>(count));
}


bool FileSession::has_command(uint32_t cmd_id) const
{
    switch (cmd_id)
    {
        case 0x0802u: // Read
        case 0x0803u: // Write
        case 0x0804u: // GetSize
        case 0x0805u: // SetSize
        case 0x0808u: // Close
        case 0x0809u: // Flush
            return true;
        default:
            return false;
    }
}

void FileSession::handle(const IpcRequest& req, IpcResponse& resp) {
    switch (req.cmd_id) {
        case 0x0802u: file_read_cmd(path_, req, resp); break;
        case 0x0803u: file_write_cmd(path_, writable_, req, resp); break;
        case 0x0804u: file_get_size_cmd(path_, resp); break;
        case 0x0805u: file_set_size_cmd(path_, writable_, req, resp); break;
        case 0x0808u: resp.set_result(0u); break;   // Close (closed by svcCloseHandle)
        case 0x0809u: resp.set_result(0u); break;   // Flush
        default:      resp.set_result(0xD900182Fu); break;
    }
}


bool DirSession::has_command(uint32_t cmd_id) const {
    switch (cmd_id) {
        case 0x0801u: // Read
        case 0x0802u: // Close
            return true;
        default:
            return false;
    }
}

void DirSession::handle(const IpcRequest& req, IpcResponse& resp) {
    switch (req.cmd_id) {
        case 0x0801u: // Read
            dir_read_cmd(entries_, cursor_, req, resp);
            break;
        case 0x0802u: // Close
            resp.set_result(0u);
            break;
        default:
            resp.set_result(0xD900182Fu);
            break;
    }
}


bool FsUserService::has_command(uint32_t cmd_id) const
{
    switch (cmd_id)
    {
        case 0x0801u: // Initialize
        case 0x0861u: // InitializeWithSdkVersion
        case 0x080Cu: // OpenArchive
        case 0x080Eu: // CloseArchive
        case 0x0802u: // OpenFile
        case 0x0803u: // OpenFileDirectly
        case 0x0804u: // DeleteFile
        case 0x0805u: // RenameFile
        case 0x0806u: // DeleteDirectory
        case 0x0808u: // CreateFile
        case 0x0809u: // CreateDirectory
        case 0x080Bu: // OpenDirectory
        case 0x084Cu: // FormatSaveData
        case 0x0851u: // CreateExtSaveData
            return true;
        default:
            return false;
    }
}




void close_archive_cmd(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 2) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t lo = req.normal[0];
    const uint32_t hi = req.normal[1];

    std::shared_ptr<ArchiveObject> archive = archive_from_words(lo, hi);
    if (archive == nullptr) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    fab::kern::process_handle_table().close(lo);
    resp.set_result(0u);
}




void open_file_directly_cmd(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 8u) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const ArchiveKind kind = archive_kind_for(req.normal[1]);
    if (kind == ArchiveKind::Unsupported) {
        resp.set_result(0xC8804478u);
        return;
    }

    auto arc_lowpath = decode_lowpath(req, 2, req.normal[2]);
    if (!arc_lowpath) {
        resp.set_result(0xD900182Fu);
        return;
    }

    uint64_t ext_id = 0u;
    if (kind == ArchiveKind::ExtSaveData) {
        if (arc_lowpath->size() < 12u) {
            resp.set_result(0xD900182Fu);
            return;
        }
        const uint32_t lo = static_cast<uint32_t>(static_cast<unsigned char>((*arc_lowpath)[4])) |
                            (static_cast<uint32_t>(static_cast<unsigned char>((*arc_lowpath)[5])) << 8) |
                            (static_cast<uint32_t>(static_cast<unsigned char>((*arc_lowpath)[6])) << 16) |
                            (static_cast<uint32_t>(static_cast<unsigned char>((*arc_lowpath)[7])) << 24);
        const uint32_t hi = static_cast<uint32_t>(static_cast<unsigned char>((*arc_lowpath)[8])) |
                            (static_cast<uint32_t>(static_cast<unsigned char>((*arc_lowpath)[9])) << 8) |
                            (static_cast<uint32_t>(static_cast<unsigned char>((*arc_lowpath)[10])) << 16) |
                            (static_cast<uint32_t>(static_cast<unsigned char>((*arc_lowpath)[11])) << 24);
        ext_id = static_cast<uint64_t>(lo) | (static_cast<uint64_t>(hi) << 32);
    }

    auto root = archive_root(fs_roots(), kind, ext_id);
    if (!root) {
        resp.set_result(0xC8804478u);
        return;
    }

    const uint32_t open_result = check_archive_open(kind, *root);
    if (open_result != 0u) {
        resp.set_result(open_result);
        return;
    }

    auto guest = decode_lowpath(req, 0, req.normal[4]);
    if (!guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t flags = req.normal[6];
    const bool writable = (flags & 0x2u) != 0u;
    const bool create = (flags & 0x4u) != 0u;

    if (kind == ArchiveKind::RomFs) {
        resp.set_result(0xC8804478u);
        return;
    }

    auto p = safe_join_utf8(*root, *guest);
    if (!p) {
        resp.set_result(0xD900182Fu);
        return;
    }

    std::error_code ec;
    if (!std::filesystem::is_regular_file(*p, ec) || ec) {
        if (!create) {
            resp.set_result(0xC8804464u);
            return;
        }
        std::error_code ec2;
        std::filesystem::create_directories(p->parent_path(), ec2);
        std::ofstream out(*p, std::ios::binary);
        if (!out.is_open()) {
            resp.set_result(0xC8A0D000u);
            return;
        }
    }

    auto session = std::make_shared<FileSession>(*p, writable);
    const uint32_t h = fab::kern::process_handle_table().add(session);
    resp.set_result(0u);
    resp.add_move_handle(h);
}


void FsUserService::handle(const IpcRequest& req, IpcResponse& resp)
{
    switch (req.cmd_id) {
        case 0x0801u:
        case 0x0861u:
            resp.set_result(0u);
            break;
        case 0x080Cu:
            open_archive_cmd(req, resp);
            break;
        case 0x080Eu:
            close_archive_cmd(req, resp);
            break;
        case 0x0802u:
            open_file_cmd(req, resp);
            break;
        case 0x0803u:
            open_file_directly_cmd(req, resp);
            break;
        case 0x0804u:
            fs_delete_cmd(req, resp, false);
            break;
        case 0x0806u:
            fs_delete_cmd(req, resp, true);
            break;
        case 0x0805u:
            fs_rename_cmd(req, resp);
            break;
        case 0x0808u:
            fs_create_file_cmd(req, resp);
            break;
        case 0x0809u:
            fs_create_dir_cmd(req, resp);
            break;
        case 0x080Bu:
            open_directory_cmd(req, resp);
            break;
        case 0x084Cu:
            fs_format_archive_cmd(req, resp, false);
            break;
        case 0x0851u:
            fs_format_archive_cmd(req, resp, true);
            break;
        default:
            resp.set_result(0xD900182Fu);
            break;
    }
}

}  // namespace

std::shared_ptr<Service> make_fs_user_service() {
    return std::make_shared<FsUserService>();
}

}  // namespace hle
}  // namespace fab
