#pragma once

#include <filesystem>
#include <string>

namespace fab {

// SDL/ImGui strings are UTF-8; Windows narrow file APIs are ANSI, so never use path(std::string).
inline std::filesystem::path path_from_utf8(const std::string& utf8) { return std::filesystem::u8path(utf8); }

// u8string() yields UTF-8 bytes as std::string in C++17; safe to hand straight to SDL/ImGui.
inline std::string path_to_utf8(const std::filesystem::path& p) { return p.u8string(); }

}  // namespace fab
