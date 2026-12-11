#pragma once

#include <filesystem>

#include "game/guest.hpp"
#include "platform/config.hpp"

// Opens the SDL3 window and runs until quit. The settings overlay edits cfg and saves it to
// config_file; notices_dir holds THIRD_PARTY_NOTICES.txt. Returns the process exit code
// (3 when a setting needs a restart through the launcher).
int run_window(fab::Config& cfg, fab::GuestRunner& runner, const std::filesystem::path& config_file,
               const std::filesystem::path& notices_dir);
