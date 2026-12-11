// src/hle/romfs_builder.hpp
//
// Builds 3DS RomFS images for the HLE layer.
// The generated image is a *level-3* RomFS: a header, directory and file hash
// tables, directory and file metadata, then the file data.

#ifndef FABSTYLE_HLE_ROMFS_BUILDER_HPP
#define FABSTYLE_HLE_ROMFS_BUILDER_HPP

#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "hle/fs_archive.hpp"

namespace fab::hle {

// One file destined for the RomFS image.
struct RomfsSource {
    // UTF-8 path parts of the file, relative to the RomFS root.
    std::vector<std::string> components;
    // Host file backing this entry.
    std::filesystem::path src;
    uint64_t size = 0;
};

// Base files and overlay files merged; overlay wins for the same relative path.
// Result is sorted by `components`. `overlay` may be empty.
std::vector<RomfsSource> gather_romfs_sources(const std::filesystem::path& base,
                                              const std::filesystem::path& overlay);

// Serialise a level-3 RomFS image in memory.
std::vector<uint8_t> build_romfs_bytes(const std::vector<RomfsSource>& files);

// Write the merged image to `out_path`; creates parent directories as needed.
bool build_romfs_image(const std::filesystem::path& base,
                       const std::filesystem::path& overlay,
                       const std::filesystem::path& out_path);

// Sorted (relative path, size, mtime) list rendered as text.
std::string romfs_fingerprint(const std::vector<RomfsSource>& files);

// When `roots.romfs_image` is set, rebuild it if the sidecar file
// `roots.romfs_image + ".hash"` does not match `romfs_fingerprint`.
// Returns true when the image is usable.
bool ensure_romfs_image(const FsRoots& roots);

// RomFS name hash for a single path component.
uint32_t romfs_path_hash(uint32_t parent_offset, const std::u16string& name);

} // namespace fab::hle

#endif // FABSTYLE_HLE_ROMFS_BUILDER_HPP
