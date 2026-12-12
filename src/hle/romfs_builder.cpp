#include "hle/romfs_builder.hpp"

#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <sstream>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "platform/utf8path.hpp"

namespace fab::hle {

namespace {

constexpr uint32_t kNone = 0xFFFFFFFFu;


struct RomfsTreeDir { std::u16string name; uint32_t parent = 0; std::vector<uint32_t> dirs; std::vector<uint32_t> files; };
struct RomfsTreeFile { std::u16string name; uint32_t parent = 0; const RomfsSource* src = nullptr; };
struct RomfsTree { std::vector<RomfsTreeDir> dirs; std::vector<RomfsTreeFile> files; };

RomfsTree build_romfs_tree(const std::vector<RomfsSource>& sources) {
    RomfsTree t;
    t.dirs.push_back(RomfsTreeDir{});
    std::map<std::pair<uint32_t, std::u16string>, uint32_t> dir_index;
    for (const auto& s : sources) {
        const std::vector<std::string>& components = s.components;
        if (components.empty()) continue;
        uint32_t cur = 0;
        for (size_t i = 0; i + 1 < components.size(); ++i) {
            if (components[i].empty()) continue;
            const std::u16string u16 = utf8_to_utf16(components[i]);
            const auto key = std::make_pair(cur, u16);
            auto it = dir_index.find(key);
            uint32_t idx;
            if (it == dir_index.end()) {
                RomfsTreeDir d;
                d.name = u16;
                d.parent = cur;
                t.dirs.push_back(std::move(d));
                idx = static_cast<uint32_t>(t.dirs.size() - 1);
                t.dirs[cur].dirs.push_back(idx);
                dir_index.emplace(key, idx);
            } else {
                idx = it->second;
            }
            cur = idx;
        }
        if (components.back().empty()) continue;
        RomfsTreeFile f;
        f.name = utf8_to_utf16(components.back());
        f.parent = cur;
        f.src = &s;
        t.files.push_back(std::move(f));
        t.dirs[cur].files.push_back(static_cast<uint32_t>(t.files.size() - 1));
    }
    return t;
}


std::vector<uint32_t> romfs_entry_offsets(const RomfsTree& tree, bool directories) {
    const size_t count = directories ? tree.dirs.size() : tree.files.size();
    std::vector<uint32_t> offsets;
    offsets.reserve(count);

    uint32_t offset = 0;
    for (size_t i = 0; i < count; ++i) {
        offsets.push_back(offset);
        const size_t name_units = directories ? tree.dirs[i].name.size()
                                              : tree.files[i].name.size();
        const uint32_t name_bytes = static_cast<uint32_t>(2 * name_units);
        const uint32_t aligned = (name_bytes + 3) & ~3u;
        offset += directories ? 0x18u + aligned : 0x20u + aligned;
    }

    return offsets;
}


void romfs_hash_chains(const RomfsTree& tree, bool directories, const std::vector<uint32_t>& offsets, const std::vector<uint32_t>& parent_offsets, uint32_t bucket_count, std::vector<uint32_t>& heads, std::vector<uint32_t>& next) {
    const size_t count = directories ? tree.dirs.size() : tree.files.size();
    const uint32_t buckets = (bucket_count == 0u) ? 1u : bucket_count;

    heads.assign(buckets, 0xFFFFFFFFu);
    next.assign(count, 0xFFFFFFFFu);

    for (size_t k = 0; k < count; ++k) {
        const uint32_t parent = directories ? tree.dirs[k].parent : tree.files[k].parent;
        const std::u16string& name = directories ? tree.dirs[k].name : tree.files[k].name;

        if (parent >= parent_offsets.size()) {
            continue;
        }

        const uint32_t parent_off = parent_offsets[parent];
        const uint32_t bucket = romfs_path_hash(parent_off, name) % buckets;

        next[k] = heads[bucket];
        heads[bucket] = offsets[k];
    }
}


void write_romfs_dir_entries(std::vector<uint8_t>& out, size_t base, const RomfsTree& tree, const std::vector<uint32_t>& dir_offsets, const std::vector<uint32_t>& file_offsets, const std::vector<uint32_t>& dir_hash_next) {
  auto put_u32 = [&out](size_t pos, uint32_t value) {
    out[pos + 0] = static_cast<uint8_t>(value & 0xFFu);
    out[pos + 1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
    out[pos + 2] = static_cast<uint8_t>((value >> 16) & 0xFFu);
    out[pos + 3] = static_cast<uint8_t>((value >> 24) & 0xFFu);
  };
  auto put_u16 = [&out](size_t pos, uint16_t value) {
    out[pos + 0] = static_cast<uint8_t>(value & 0xFFu);
    out[pos + 1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
  };
  for (size_t k = 0; k < tree.dirs.size(); ++k) {
    const RomfsTreeDir& dir = tree.dirs[k];
    const size_t pos = base + static_cast<size_t>(dir_offsets[k]);
    put_u32(pos + 0x00, dir_offsets[dir.parent]);
    uint32_t sibling = kNone;
    if (k != 0u) {
      const std::vector<uint32_t>& siblings = tree.dirs[dir.parent].dirs;
      for (size_t i = 0; i + 1 < siblings.size(); ++i) {
        if (siblings[i] == static_cast<uint32_t>(k)) {
          sibling = dir_offsets[siblings[i + 1]];
          break;
        }
      }
    }
    put_u32(pos + 0x04, sibling);
    put_u32(pos + 0x08, dir.dirs.empty() ? kNone : dir_offsets[dir.dirs.front()]);
    put_u32(pos + 0x0C, dir.files.empty() ? kNone : file_offsets[dir.files.front()]);
    put_u32(pos + 0x10, dir_hash_next[k]);
    const size_t name_bytes = 2u * dir.name.size();
    put_u32(pos + 0x14, static_cast<uint32_t>(name_bytes));
    for (size_t i = 0; i < dir.name.size(); ++i) {
      put_u16(pos + 0x18 + 2u * i, static_cast<uint16_t>(dir.name[i]));
    }
  }
}


void write_romfs_file_entries(std::vector<uint8_t>& out, size_t base, const RomfsTree& tree, const std::vector<uint32_t>& dir_offsets, const std::vector<uint32_t>& file_offsets, const std::vector<uint64_t>& data_offsets, const std::vector<uint32_t>& file_hash_next) {
    auto put_u16 = [](std::vector<uint8_t>& dst, size_t at, uint16_t v) {
        dst[at + 0] = static_cast<uint8_t>(v & 0xFFu);
        dst[at + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    };

    auto put_u32 = [](std::vector<uint8_t>& dst, size_t at, uint32_t v) {
        dst[at + 0] = static_cast<uint8_t>(v & 0xFFu);
        dst[at + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        dst[at + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        dst[at + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    };

    auto put_u64 = [](std::vector<uint8_t>& dst, size_t at, uint64_t v) {
        for (int i = 0; i < 8; ++i) {
            dst[at + static_cast<size_t>(i)] = static_cast<uint8_t>((v >> (8 * i)) & 0xFFu);
        }
    };

    const size_t nfiles = tree.files.size();
    for (size_t j = 0; j < nfiles; ++j) {
        if (file_offsets[j] == kNone) continue;

        const RomfsTreeFile& f = tree.files[j];
        const uint32_t parent = f.parent;
        if (parent >= tree.dirs.size()) continue;

        // Sibling: next file in the same directory's list, or kNone.
        uint32_t sibling = kNone;
        {
            const std::vector<uint32_t>& siblings = tree.dirs[parent].files;
            for (size_t i = 0; i + 1 < siblings.size(); ++i) {
                if (siblings[i] == static_cast<uint32_t>(j)) {
                    sibling = file_offsets[siblings[i + 1]];
                    break;
                }
            }
        }

        const size_t at = base + file_offsets[j];

        put_u32(out, at + 0x00, dir_offsets[parent]);
        put_u32(out, at + 0x04, sibling);
        put_u64(out, at + 0x08, data_offsets[j]);
        put_u64(out, at + 0x10, f.src ? f.src->size : 0u);
        put_u32(out, at + 0x18, file_hash_next[j]);

        const uint32_t name_bytes = static_cast<uint32_t>(f.name.size() * 2u);
        put_u32(out, at + 0x1C, name_bytes);

        size_t p = at + 0x20;
        for (char16_t c : f.name) {
            put_u16(out, p, static_cast<uint16_t>(c));
            p += 2u;
        }
    }
}

}  // namespace

uint32_t romfs_path_hash(uint32_t parent_offset, const std::u16string& name)
{
    uint32_t hash = parent_offset ^ 123456789u;
    for (const char16_t unit : name) {
        hash = (hash >> 5) | (hash << 27);
        hash ^= static_cast<uint32_t>(unit);
    }
    return hash;
}


std::vector<RomfsSource> gather_romfs_sources(const std::filesystem::path& base, const std::filesystem::path& overlay)
{
    std::map<std::vector<std::string>, RomfsSource> merged;

    const std::filesystem::path roots[2] = { base, overlay };

    for (const std::filesystem::path& root : roots) {
        if (root.empty()) continue;

        std::error_code ec;
        if (!std::filesystem::is_directory(root, ec)) continue;

        std::filesystem::recursive_directory_iterator it(root, ec);
        if (ec || it == std::filesystem::recursive_directory_iterator{}) continue;

        const std::filesystem::recursive_directory_iterator end;

        while (it != end) {
            const std::filesystem::directory_entry entry = *it;

            std::error_code iec;
            it.increment(iec);
            if (iec) break;

            std::error_code rec;
            if (!std::filesystem::is_regular_file(entry.path(), rec)) continue;

            std::error_code ec2;
            const std::filesystem::path rel = std::filesystem::relative(entry.path(), root, ec2);
            if (ec2) continue;

            std::vector<std::string> components;
            for (const auto& part : rel) {
                std::string name = part.u8string();
                if (!name.empty()) components.push_back(std::move(name));
            }

            RomfsSource s;
            s.components = components;
            s.src = entry.path();

            std::error_code sec;
            const std::uintmax_t sz = std::filesystem::file_size(entry.path(), sec);
            s.size = sec ? 0 : static_cast<std::uint64_t>(sz);

            merged[components] = s;
        }
    }

    std::vector<RomfsSource> out;
    out.reserve(merged.size());
    for (const auto& kv : merged) out.push_back(kv.second);
    return out;
}


std::vector<uint8_t> build_romfs_prefix(const std::vector<RomfsSource>& files, std::vector<uint64_t>* data_offsets_out, uint64_t* data_base_out) {
    const auto align4 = [](uint32_t x) -> uint32_t { return (x + 3u) & ~3u; };
    const auto align16 = [](size_t x) -> size_t { return (x + 0xFu) & ~static_cast<size_t>(0xFu); };
    const RomfsTree tree = build_romfs_tree(files);
    const std::vector<uint32_t> doff = romfs_entry_offsets(tree, true);
    const std::vector<uint32_t> foff = romfs_entry_offsets(tree, false);
    uint32_t dir_meta_len = 0;
    if (!doff.empty() && !tree.dirs.empty()) {
        const size_t n = tree.dirs.back().name.size();
        dir_meta_len = doff.back() + (0x18u + align4(static_cast<uint32_t>(2u * n)));
    }
    uint32_t file_meta_len = 0;
    if (!foff.empty() && !tree.files.empty()) {
        const size_t n = tree.files.back().name.size();
        file_meta_len = foff.back() + (0x20u + align4(static_cast<uint32_t>(2u * n)));
    }
    const uint32_t dir_buckets = tree.dirs.empty() ? 1u : static_cast<uint32_t>(tree.dirs.size());
    const uint32_t file_buckets = tree.files.empty() ? 1u : static_cast<uint32_t>(tree.files.size());
    std::vector<uint32_t> dheads, dnext, fheads, fnext;
    romfs_hash_chains(tree, true, doff, doff, dir_buckets, dheads, dnext);
    romfs_hash_chains(tree, false, foff, doff, file_buckets, fheads, fnext);
    const uint32_t header_length = 0x28u;
    const uint32_t dir_hash_off = 0x28u;
    const uint32_t dir_hash_len = 4u * dir_buckets;
    const uint32_t dir_meta_off = dir_hash_off + dir_hash_len;
    const uint32_t file_hash_off = dir_meta_off + dir_meta_len;
    const uint32_t file_hash_len = 4u * file_buckets;
    const uint32_t file_meta_off = file_hash_off + file_hash_len;
    const size_t file_data_off = align16(static_cast<size_t>(file_meta_off) + file_meta_len);
    std::vector<uint64_t> data_offsets(tree.files.size(), 0);
    uint64_t current = 0;
    for (size_t j = 0; j < tree.files.size(); ++j) {
        data_offsets[j] = current;
        const uint64_t sz = (tree.files[j].src != nullptr) ? tree.files[j].src->size : 0u;
        current += sz;
        current = (current + 0xFull) & ~0xFull;
    }
    if (data_offsets_out != nullptr) *data_offsets_out = data_offsets;
    if (data_base_out != nullptr) *data_base_out = file_data_off;
    std::vector<uint8_t> out(file_data_off, 0);
    auto put_u32 = [&out](size_t off, uint32_t v) {
        if (off + 4u > out.size()) return;
        out[off + 0] = static_cast<uint8_t>(v & 0xFFu);
        out[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        out[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        out[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    };
    put_u32(0x00, header_length);
    put_u32(0x04, dir_hash_off);
    put_u32(0x08, dir_hash_len);
    put_u32(0x0C, dir_meta_off);
    put_u32(0x10, dir_meta_len);
    put_u32(0x14, file_hash_off);
    put_u32(0x18, file_hash_len);
    put_u32(0x1C, file_meta_off);
    put_u32(0x20, file_meta_len);
    put_u32(0x24, static_cast<uint32_t>(file_data_off));
    for (size_t i = 0; i < dheads.size(); ++i) put_u32(static_cast<size_t>(dir_hash_off) + 4u * i, dheads[i]);
    for (size_t i = 0; i < fheads.size(); ++i) put_u32(static_cast<size_t>(file_hash_off) + 4u * i, fheads[i]);
    write_romfs_dir_entries(out, static_cast<size_t>(dir_meta_off), tree, doff, foff, dnext);
    write_romfs_file_entries(out, static_cast<size_t>(file_meta_off), tree, doff, foff, data_offsets, fnext);
    return out;
}


bool build_romfs_image(const std::filesystem::path& base, const std::filesystem::path& overlay, const std::filesystem::path& out_path) {
    try {
        const auto files = gather_romfs_sources(base, overlay);

        std::vector<uint64_t> offsets;
        uint64_t data_base = 0;
        const auto prefix = build_romfs_prefix(files, &offsets, &data_base);

        std::error_code ec;
        std::filesystem::create_directories(out_path.parent_path(), ec);

        std::ofstream out(out_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return false;
        }

        out.write(reinterpret_cast<const char*>(prefix.data()), static_cast<std::streamsize>(prefix.size()));
        if (out.fail()) {
            return false;
        }

        if (!write_romfs_data_stream(out, files, offsets, data_base)) {
            return false;
        }

        out.close();
        return !out.fail();
    } catch (...) {
        return false;
    }
}


std::string romfs_fingerprint(const std::vector<RomfsSource>& files) {
    std::string out;
    out += "romfs-builder-v2\n";
    try {
        for (const RomfsSource& f : files) {
            std::string line;

            bool first = true;
            for (const std::string& c : f.components) {
                if (!first) line += '/';
                first = false;
                line += c;
            }

            line += '|';
            line += std::to_string(static_cast<std::uint64_t>(f.size));
            line += '|';

            std::uint64_t mtime = 0;
            {
                std::error_code ec;
                const auto ft = std::filesystem::last_write_time(f.src, ec);
                if (!ec) {
                    mtime = static_cast<std::uint64_t>(ft.time_since_epoch().count());
                } else {
                    mtime = 0;
                }
            }

            line += std::to_string(mtime);
            line += '\n';

            out += line;
        }
    } catch (...) {
        return out;
    }
    return out;
}


bool ensure_romfs_image(const FsRoots& roots)
{
    try {
        if (roots.romfs_image.empty()) {
            return false;
        }

        const auto files = gather_romfs_sources(roots.romfs, roots.romfs_overlay);
        const std::string fp = romfs_fingerprint(files);

        std::filesystem::path sidecar = roots.romfs_image;
        sidecar += ".hash";

        std::error_code ec;
        const bool image_exists = std::filesystem::is_regular_file(roots.romfs_image, ec) && !ec;

        if (image_exists) {
            std::ifstream in(sidecar, std::ios::binary);
            if (in) {
                std::stringstream ss;
                ss << in.rdbuf();
                if (ss.str() == fp) {
                    return true;
                }
            }
        }

        if (!build_romfs_image(roots.romfs, roots.romfs_overlay, roots.romfs_image)) {
            return false;
        }

        std::ofstream out(sidecar, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        out << fp;
        out.flush();
        if (!out) {
            return false;
        }

        return true;
    } catch (...) {
        return false;
    }
}


bool write_romfs_data_stream(std::ofstream& out, const std::vector<RomfsSource>& sources,
                             const std::vector<uint64_t>& data_offsets, uint64_t data_base) {
    const std::size_t count = (sources.size() < data_offsets.size()) ? sources.size() : data_offsets.size();

    std::vector<char> buf(static_cast<std::size_t>(1u) << 20);

    for (std::size_t j = 0; j < count; ++j) {
        out.seekp(static_cast<std::streamoff>(data_base + data_offsets[j]), std::ios::beg);
        if (out.fail()) return false;

        std::ifstream in(sources[j].src, std::ios::binary);
        if (!in.is_open()) continue;

        for (;;) {
            in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
            const std::streamsize n = in.gcount();
            if (n > 0) {
                out.write(buf.data(), n);
                if (out.fail()) return false;
            }
            if (n == 0) break;
        }
    }

    return !out.fail();
}

}  // namespace fab::hle
