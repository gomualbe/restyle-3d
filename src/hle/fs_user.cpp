#include "hle/fs_user.hpp"

#include <cstddef>
#include <fstream>
#include <memory>
#include <system_error>
#include <optional>
#include <string>

#include "fabstyle/mem.h"
#include <memory>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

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

}  // namespace


ArchiveObject::ArchiveObject(ArchiveKind kind, std::filesystem::path root, uint64_t ext_id)
    : Service("fs:archive"), kind_(kind), root_(std::move(root)), ext_id_(ext_id) {}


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


FileSession::FileSession(std::filesystem::path path, bool writable)
    : Service("fs:file"),
      path_(std::move(path)),
      writable_(writable) {}

FsUserService::FsUserService() : Service("fs:USER") {}

std::shared_ptr<Service> make_fs_user_service() {
    return std::make_shared<FsUserService>();
}


std::optional<std::u16string> read_guest_u16(uint32_t addr, uint32_t units)
{
    if (units > 0x200u)
        return std::nullopt;

    std::u16string out;
    out.reserve(units);
    for (uint32_t i = 0; i < units; ++i)
        out.push_back(static_cast<char16_t>(MEM_READ16(addr + 2u * i)));

    return out;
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

std::optional<std::u16string> client_path(uint32_t buffer_id)
{
    uint32_t addr = 0u;
    uint32_t size = 0u;

    if (!client_static_buffer(buffer_id, &addr, &size))
        return std::nullopt;

    return read_guest_u16(addr, size / 2u);
}


uint32_t open_archive_cmd(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 3) {
        resp.set_result(0xD900182Fu);
        return 0;
    }

    const ArchiveKind kind = archive_kind_for(req.normal[0]);
    if (kind == ArchiveKind::Unsupported) {
        resp.set_result(0xC8804478u);
        return 0;
    }

    std::uint64_t ext_id =
        (static_cast<std::uint64_t>(req.normal.size() > 4 ? req.normal[4] : 0) << 32) |
        static_cast<std::uint64_t>(req.normal.size() > 3 ? req.normal[3] : 0);

    const std::optional<std::filesystem::path> root = archive_root(fs_roots(), kind, ext_id);
    if (!root.has_value()) {
        resp.set_result(0xC8804478u);
        return 0;
    }

    const uint32_t result = check_archive_open(kind, *root);
    if (result != 0) {
        resp.set_result(result);
        return 0;
    }

    auto obj = std::make_shared<ArchiveObject>(kind, *root, ext_id);
    const uint32_t h = fab::kern::process_handle_table().add(obj);

    resp.set_result(0u);
    resp.add_copy_handle(h);
    return 0;
}


std::shared_ptr<ArchiveObject> archive_from_request(const IpcRequest& req)
{
    if (req.handles.empty()) return nullptr;
    auto obj = fab::kern::process_handle_table().get(req.handles[0]);
    return std::dynamic_pointer_cast<ArchiveObject>(obj);
}


void open_file_cmd(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 3u) {
        resp.set_result(0xD900182Fu);
        return;
    }
    auto archive = archive_from_request(req);
    if (!archive) {
        resp.set_result(0xD8E007F7u);
        return;
    }
    auto guest = client_path(0u);
    if (!guest) {
        resp.set_result(0xD900182Fu);
        return;
    }
    const uint32_t flags = req.normal[2];
    const bool writable = (flags & 0x2u) != 0u;
    const bool create   = (flags & 0x4u) != 0u;
    std::optional<std::filesystem::path> p;
    if (archive->kind() == ArchiveKind::RomFs) {
        if (writable || create) {
            resp.set_result(0xC8A0D000u);
            return;
        }
        p = resolve_romfs_file(fs_roots(), *guest);
        if (!p) {
            resp.set_result(0xC8804464u);
            return;
        }
    } else {
        p = safe_join(archive->root(), *guest);
        if (!p) {
            resp.set_result(0xD900182Fu);
            return;
        }
        std::error_code ec;
        if (!std::filesystem::is_regular_file(*p, ec)) {
            if (!create) {
                resp.set_result(0xC8804464u);
                return;
            }
            std::filesystem::create_directories((*p).parent_path(), ec);
            std::ofstream out(*p, std::ios::binary);
        }
    }
    auto session = std::make_shared<FileSession>(*p, writable && archive->kind() != ArchiveKind::RomFs);
    const uint32_t h = fab::kern::process_handle_table().add(session);
    resp.set_result(0u);
    resp.add_copy_handle(h);
}


void file_read_cmd(const std::filesystem::path& file, const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 3) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint64_t offset = (static_cast<uint64_t>(req.normal[1]) << 32) | req.normal[0];
    const uint32_t want = req.normal[2];

    uint32_t addr = 0, bufsize = 0;
    if (!client_static_buffer(0, &addr, &bufsize)) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t n = want < bufsize ? want : bufsize;

    std::vector<uint8_t> tmp(n);
    const std::size_t got = n == 0 ? 0 : host_read_file(file, offset, tmp.data(), n);

    if (got > 0 && !write_guest_bytes(addr, tmp.data(), static_cast<uint32_t>(got))) {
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

    uint32_t addr    = 0;
    uint32_t bufsize = 0;
    if (!client_static_buffer(0, &addr, &bufsize)) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t n = want < bufsize ? want : bufsize;

    std::vector<uint8_t> tmp(n);
    for (uint32_t i = 0; i < n; ++i) {
        tmp[i] = static_cast<uint8_t>(MEM_READ8(addr + i));
    }

    if (n == 0) {
        resp.set_result(0u);
        resp.add_value(0u);
        return;
    }

    if (!host_write_file(file, offset, tmp.data(), n)) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    resp.set_result(0u);
    resp.add_value(n);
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


bool FileSession::has_command(uint32_t cmd_id) const
{
    switch (cmd_id)
    {
        case 0x080200C2u: // Read
        case 0x08030102u: // Write
        case 0x08040000u: // GetSize
        case 0x08050080u: // SetSize
        case 0x08080000u: // Close
        case 0x08090000u: // Flush
            return true;
        default:
            return false;
    }
}


void FileSession::handle(const IpcRequest& req, IpcResponse& resp) {
    switch (req.cmd_id) {
        case 0x080200C2u: file_read_cmd(path_, req, resp); break;
        case 0x08030102u: file_write_cmd(path_, writable_, req, resp); break;
        case 0x08040000u: file_get_size_cmd(path_, resp); break;
        case 0x08050080u: file_set_size_cmd(path_, writable_, req, resp); break;
        case 0x08080000u: resp.set_result(0u); break;   // Close
        case 0x08090000u: resp.set_result(0u); break;   // Flush
        default:          resp.set_result(0xD900182Fu); break;
    }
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


void dir_read_cmd(const std::vector<std::filesystem::path>& entries, std::size_t& cursor, const IpcRequest& req, IpcResponse& resp)
{
    if (req.normal.empty()) {
        resp.set_result(0xD900182Fu);
        return;
    }

    uint32_t addr = 0;
    uint32_t bufsize = 0;
    if (!client_static_buffer(0, &addr, &bufsize)) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const std::size_t size = entries.size();
    if (cursor > size) cursor = size;
    const std::size_t remaining = size - cursor;

    const std::size_t capacity = static_cast<std::size_t>(bufsize) / 0x228u;

    std::size_t count = req.normal[0];
    if (count > remaining) count = remaining;
    if (count > capacity) count = capacity;

    for (std::size_t k = 0; k < count; ++k) {
        const uint32_t base = addr + static_cast<uint32_t>(k * 0x228u);
        const std::filesystem::path& p = entries[cursor + k];

        for (std::size_t i = 0; i < 0x228u; ++i) {
            MEM_WRITE8(base + static_cast<uint32_t>(i), 0);
        }

        const std::string nm = p.filename().u8string();
        std::u16string name = utf8_to_utf16(nm);
        if (name.size() > 0x105u) {
            name.resize(0x105u);
        }

        for (std::size_t i = 0; i < name.size(); ++i) {
            MEM_WRITE16(base + static_cast<uint32_t>(2 * i), static_cast<uint16_t>(name[i]));
        }

        std::error_code ec;
        const bool dir = std::filesystem::is_directory(p, ec) && !ec;
        MEM_WRITE8(base + 0x21Au, dir ? 1 : 0);

        if (!dir) {
            uint64_t sz = 0;
            const std::uintmax_t f = std::filesystem::file_size(p, ec);
            if (!ec) sz = static_cast<uint64_t>(f);
            MEM_WRITE64(base + 0x220u, sz);
        }
    }

    cursor += count;
    resp.set_result(0u);
    resp.add_value(static_cast<uint32_t>(count));
}


bool DirSession::has_command(uint32_t cmd_id) const {
    switch (cmd_id) {
        case 0x08010042u: // Read
            return true;
        case 0x08020000u: // Close
            return true;
        default:
            return false;
    }
}

void DirSession::handle(const IpcRequest& req, IpcResponse& resp) {
    switch (req.cmd_id) {
        case 0x08010042u: // Read
            dir_read_cmd(entries_, cursor_, req, resp);
            break;
        case 0x08020000u: // Close
            resp.set_result(0u);
            break;
        default:
            resp.set_result(0xD900182Fu);
            break;
    }
}


void fs_delete_cmd(const IpcRequest& req, IpcResponse& resp, bool directory)
{
    auto archive = archive_from_request(req);
    if (!archive) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    auto guest = client_path(0);
    if (!guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto p = safe_join(archive->root(), *guest);
    if (!p) {
        resp.set_result(0xD900182Fu);
        return;
    }

    std::error_code ec;
    const bool ok_kind = directory ? std::filesystem::is_directory(*p, ec)
                                   : std::filesystem::is_regular_file(*p, ec);
    if (!ok_kind || ec) {
        resp.set_result(0xC8804464u);
        return;
    }

    bool removed = false;
    if (directory) {
        const bool empty = std::filesystem::is_empty(*p, ec);
        if (!empty && !ec) {
            resp.set_result(0xC8A0D000u);
            return;
        }
        if (!ec) removed = std::filesystem::remove(*p, ec);
    } else {
        removed = std::filesystem::remove(*p, ec);
    }

    if (ec || !removed) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    resp.set_result(0u);
}


void fs_rename_cmd(const IpcRequest& req, IpcResponse& resp) {
    auto archive = archive_from_request(req);
    if (!archive) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    auto src_guest = client_path(0);
    auto dst_guest = client_path(1);
    if (!src_guest || !dst_guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto src = safe_join(archive->root(), *src_guest);
    auto dst = safe_join(archive->root(), *dst_guest);
    if (!src || !dst) {
        resp.set_result(0xD900182Fu);
        return;
    }

    std::error_code ec;
    if (!std::filesystem::exists(*src, ec) || ec) {
        resp.set_result(0xC8804464u);
        return;
    }

    std::filesystem::create_directories(dst->parent_path(), ec);  // errors ignored

    std::filesystem::rename(*src, *dst, ec);
    if (ec) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    resp.set_result(0u);
}


void fs_create_cmd(const IpcRequest& req, IpcResponse& resp, bool directory)
{
    auto archive = archive_from_request(req);
    if (!archive) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    auto guest = client_path(0);
    if (!guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto p = safe_join(archive->root(), *guest);
    if (!p) {
        resp.set_result(0xD900182Fu);
        return;
    }

    std::error_code ec;
    const bool exists = std::filesystem::exists(*p, ec);
    if (!ec && exists) {
        resp.set_result(0xC8A082B0u); // already exists
        return;
    }

    if (directory) {
        std::filesystem::create_directories(*p, ec);
        if (ec) {
            resp.set_result(0xC8A0D000u);
            return;
        }
        resp.set_result(0u);
        return;
    }

    if (req.normal.size() < 2) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint64_t size =
        (static_cast<uint64_t>(req.normal[1]) << 32) | req.normal[0];

    std::filesystem::create_directories(p->parent_path(), ec); // errors ignored

    {
        std::ofstream out(*p, std::ios::binary);
        out.close();
    }

    std::filesystem::resize_file(*p, static_cast<std::uintmax_t>(size), ec);
    if (ec) {
        resp.set_result(0xC8A0D000u);
        return;
    }

    resp.set_result(0u);
}


void fs_open_directory_cmd(const IpcRequest& req, IpcResponse& resp)
{
    auto archive = archive_from_request(req);
    if (!archive) {
        resp.set_result(0xD8E007F7u);
        return;
    }

    auto guest = client_path(0);
    if (!guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    auto p = safe_join(archive->root(), *guest);
    if (!p) {
        resp.set_result(0xD900182Fu);
        return;
    }

    std::error_code ec;
    const bool is_dir = std::filesystem::is_directory(*p, ec);
    if (ec || !is_dir) {
        resp.set_result(0xC8804464u);
        return;
    }

    auto session = std::make_shared<DirSession>(*p);
    const uint32_t h = fab::kern::process_handle_table().add(session);
    resp.set_result(0u);
    resp.add_copy_handle(h);
}


void fs_format_archive_cmd(const IpcRequest& req, IpcResponse& resp, bool ext)
{
    std::optional<std::filesystem::path> root;

    if (!ext) {
        root = archive_root(fs_roots(), ArchiveKind::SaveData, 0);
    } else {
        if (req.normal.size() < 2) {
            resp.set_result(0xD900182Fu);
            return;
        }

        const uint64_t id = (static_cast<uint64_t>(req.normal[1]) << 32) | req.normal[0];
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


void open_file_directly_cmd(const IpcRequest& req, IpcResponse& resp) {
    if (req.normal.size() < 6u) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const auto kind = archive_kind_for(req.normal[0]);
    if (kind == ArchiveKind::Unsupported) {
        resp.set_result(0xC8804478u);
        return;
    }

    const auto root = archive_root(fs_roots(), kind, 0);
    if (!root) {
        resp.set_result(0xC8804478u);
        return;
    }

    const auto guest = client_path(0);
    if (!guest) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t flags = req.normal[5];
    bool writable = (flags & 0x2u) != 0u;
    const bool create = (flags & 0x4u) != 0u;

    std::optional<std::filesystem::path> p;

    if (kind == ArchiveKind::RomFs) {
        if (writable || create) {
            resp.set_result(0xC8A0D000u);
            return;
        }
        p = resolve_romfs_file(fs_roots(), *guest);
        if (!p) {
            resp.set_result(0xC8804464u);
            return;
        }
        writable = false;
    } else {
        p = safe_join(*root, *guest);
        if (!p) {
            resp.set_result(0xD900182Fu);
            return;
        }

        std::error_code ec;
        const bool regular = std::filesystem::is_regular_file(*p, ec);
        if (!regular) {
            if (!create) {
                resp.set_result(0xC8804464u);
                return;
            }
            std::filesystem::create_directories((*p).parent_path(), ec);
            std::ofstream out(*p, std::ios::binary);
        }
    }

    auto session = std::make_shared<FileSession>(*p, writable);
    const uint32_t h = fab::kern::process_handle_table().add(session);
    resp.set_result(0u);
    resp.add_copy_handle(h);
}

bool FsUserService::has_command(uint32_t cmd_id) const {
    switch (cmd_id) {
        case 0x08010002u:
        case 0x08610042u:
        case 0x080C00C2u:
        case 0x080E0080u:
        case 0x080201C2u:
        case 0x08030204u:
        case 0x08040142u:
        case 0x08050244u:
        case 0x08060142u:
        case 0x08080202u:
        case 0x08090182u:
        case 0x080B0102u:
        case 0x084C0242u:
        case 0x08510242u:
            return true;
        default:
            return false;
    }
}

void FsUserService::handle(const IpcRequest& req, IpcResponse& resp) {
    switch (req.cmd_id) {
        case 0x08010002u:
        case 0x08610042u:
            resp.set_result(0u);
            break;

        case 0x080C00C2u:
            open_archive_cmd(req, resp);
            break;

        case 0x080E0080u: {
            if (!req.handles.empty()) {
                fab::kern::process_handle_table().close(req.handles[0]);
            }
            resp.set_result(0u);
            break;
        }

        case 0x08030204u:
            open_file_directly_cmd(req, resp);
            break;

        case 0x080201C2u:
            open_file_cmd(req, resp);
            break;

        case 0x08040142u:
            fs_delete_cmd(req, resp, false);
            break;

        case 0x08060142u:
            fs_delete_cmd(req, resp, true);
            break;

        case 0x08050244u:
            fs_rename_cmd(req, resp);
            break;

        case 0x08080202u:
            fs_create_cmd(req, resp, false);
            break;

        case 0x08090182u:
            fs_create_cmd(req, resp, true);
            break;

        case 0x080B0102u:
            fs_open_directory_cmd(req, resp);
            break;

        case 0x084C0242u:
            fs_format_archive_cmd(req, resp, false);
            break;

        case 0x08510242u:
            fs_format_archive_cmd(req, resp, true);
            break;

        default:
            resp.set_result(0xD900182Fu);
            break;
    }
}

}  // namespace hle
}  // namespace fab
