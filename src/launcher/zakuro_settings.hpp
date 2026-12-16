// Writes the launcher's settings into Zakuro's settings.toml. Zakuro reads it from %APPDATA%\zakuro even
// with --data, so the launcher starts Zakuro with APPDATA = <data>/zakuro-appdata (zakuro_appdata_dir) and
// the player's own Zakuro settings stay untouched.
// Written by qwen4-35b-a3b.
#pragma once

#include <filesystem>
#include <string>

#include "platform/config.hpp"

namespace fab {

// Sets the top-level layout, filter, volume and mute keys; every other line stays byte-identical.
std::string merge_zakuro_settings(const std::string& toml, const Config& cfg);
// <data>/zakuro-appdata, passed to Zakuro as APPDATA.
std::filesystem::path zakuro_appdata_dir(const std::filesystem::path& data_dir);
// Reads <zakuro_appdata_dir>/zakuro/settings.toml (or nothing), merges, writes it back. False on IO errors.
bool write_zakuro_settings(const std::filesystem::path& data_dir, const Config& cfg);

}  // namespace fab
