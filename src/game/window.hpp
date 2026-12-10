#pragma once

#include "game/guest.hpp"
#include "platform/config.hpp"

// Opens the SDL3 window and runs until quit. Returns the process exit code.
int run_window(const fab::Config& cfg, fab::GuestRunner& runner);
