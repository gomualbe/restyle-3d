// Pauses the guest while the settings overlay is open. Kept apart from settings_ui.cpp so the
// launcher can use the settings screens without linking the game runtime.
#include "ui/settings_ui.hpp"

#include "game/guest.hpp"

namespace fab {

void set_overlay_guest_paused(GuestRunner& runner, bool open) {
    if (open) {
        runner.pause();
    } else {
        runner.resume();
    }
}

}  // namespace fab
