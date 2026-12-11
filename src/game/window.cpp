// Windowed shell: SDL3 window and renderer, ImGui status overlay, screen rectangles.
#include <SDL3/SDL.h>

#include <cstdio>
#include <map>
#include <string>

#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"

#include "game/guest.hpp"
#include "game/input.hpp"
#include "game/screens.hpp"
#include "game/window.hpp"
#include "platform/config.hpp"
#include "ui/settings_ui.hpp"

namespace {

// Applies window mode, size and vsync from the config; called after a Video change.
void apply_video_config(SDL_Window* win, SDL_Renderer* ren, const fab::VideoConfig& v) {
    if (!win || !ren) return;

    switch (v.window_mode) {
        case fab::WindowMode::Fullscreen:
            SDL_SetWindowFullscreen(win, true);
            break;
        case fab::WindowMode::Borderless:
            SDL_SetWindowFullscreen(win, false);
            SDL_SetWindowBordered(win, false);
            SDL_SetWindowSize(win, v.width, v.height);
            break;
        case fab::WindowMode::Windowed:
            SDL_SetWindowFullscreen(win, false);
            SDL_SetWindowBordered(win, true);
            SDL_SetWindowSize(win, v.width, v.height);
            break;
    }

    SDL_SetRenderVSync(ren, v.vsync ? 1 : 0);
}

// Folds one SDL event into the overlay input. The caller clears the *_pressed flags each frame.
void track_overlay_event(const SDL_Event& e, fab::OverlayInput& oi) {
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_ESCAPE) {
        oi.esc_pressed = true;
    }
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_F1) {
        oi.f1_pressed = true;
    }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE) {
        oi.guide_pressed = true;
    }
    if ((e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) &&
        e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) {
        oi.select_held = e.gbutton.down;
    }
    if ((e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) &&
        e.gbutton.button == SDL_GAMEPAD_BUTTON_START) {
        oi.start_held = e.gbutton.down;
    }
}

std::string status_text(const fab::GuestStatus& st) {
    switch (st.state) {
    case fab::GuestState::Halted:
        return "Not playable yet: reached " + st.message + " (milestone M1)";
    case fab::GuestState::Faulted:
        return "Guest fault: " + st.message;
    default:
        return "Guest running";
    }
}

void draw_status(const fab::GuestStatus& st) {
    ImGui::SetNextWindowPos(ImVec2(8.0f, 8.0f), ImGuiCond_Always);
    ImGui::Begin("status", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                 ImGuiWindowFlags_NoNav);
    const std::string text = status_text(st);
    ImGui::TextUnformatted(text.c_str());
    ImGui::End();
}

void fill_screen(SDL_Renderer* ren, const fab::ScreenRect& r) {
    if (r.w <= 0 || r.h <= 0) return;
    const SDL_FRect fr{(float)r.x, (float)r.y, (float)r.w, (float)r.h};
    SDL_RenderFillRect(ren, &fr);
}

// Controller type and button labels for the mapper; the pad must be open (SDL_OpenGamepad on ADDED).
// Open gamepad handles by instance id. Opened on SDL_EVENT_GAMEPAD_ADDED, closed on REMOVED.
using PadMap = std::map<SDL_JoystickID, SDL_Gamepad*>;

void open_pad(PadMap& pads, SDL_JoystickID id) {
    if (pads.find(id) != pads.end()) return;
    SDL_Gamepad* g = SDL_OpenGamepad(id);
    if (g != nullptr) pads[id] = g;
}

void close_pad(PadMap& pads, SDL_JoystickID id) {
    auto it = pads.find(id);
    if (it == pads.end()) return;
    SDL_CloseGamepad(it->second);
    pads.erase(it);
}

// Controller type and button labels for the mapper. Looked up by id on every call, so a
// pad removed since the last call yields no label instead of a dangling handle.
fab::PadInfo pad_info_for(const PadMap& pads, SDL_JoystickID id) {
    fab::PadInfo info;
    auto it = pads.find(id);
    if (it == pads.end()) return info;
    info.type = SDL_GetGamepadType(it->second);
    info.label = [&pads, id](SDL_GamepadButton b) -> SDL_GamepadButtonLabel {
        auto found = pads.find(id);
        if (found == pads.end()) return SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN;
        return SDL_GetGamepadButtonLabel(found->second, b);
    };
    return info;
}

}  // namespace

int run_window(fab::Config& cfg, fab::GuestRunner& runner, const std::filesystem::path& config_file,
               const std::filesystem::path& notices_dir) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "error: SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE;
    if (cfg.video.window_mode == fab::WindowMode::Borderless) flags |= SDL_WINDOW_BORDERLESS;
    if (cfg.video.window_mode == fab::WindowMode::Fullscreen) flags |= SDL_WINDOW_FULLSCREEN;
    SDL_Window* win = SDL_CreateWindow("FabStyle", cfg.video.width, cfg.video.height, flags);
    SDL_Renderer* ren = win ? SDL_CreateRenderer(win, nullptr) : nullptr;
    if (!ren) {
        std::fprintf(stderr, "error: window/renderer: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(ren, cfg.video.vsync ? 1 : 0);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplSDL3_InitForSDLRenderer(win, ren);
    ImGui_ImplSDLRenderer3_Init(ren);

    fab::InputMapper mapper(cfg.input);
    PadMap pads;
    mapper.set_pad_info([&pads](SDL_JoystickID id) { return pad_info_for(pads, id); });

    fab::SettingsContext settings;
    settings.cfg = &cfg;
    settings.input = &mapper;
    settings.in_game = true;
    settings.config_file = config_file;
    settings.notices_dir = notices_dir;
    fab::OverlayChord chord;
    fab::OverlayInput overlay_in;
    bool overlay_open = false;
    int exit_code = 0;

    bool quit = false;
    Uint64 last_ns = SDL_GetTicksNS();
    while (!quit) {
        const Uint64 now_ns = SDL_GetTicksNS();
        const double dt = (double)(now_ns - last_ns) / 1e9;
        last_ns = now_ns;

        overlay_in.esc_pressed = false;
        overlay_in.f1_pressed = false;
        overlay_in.guide_pressed = false;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT) quit = true;
            if (e.type == SDL_EVENT_GAMEPAD_ADDED) open_pad(pads, e.gdevice.which);
            if (e.type == SDL_EVENT_GAMEPAD_REMOVED) close_pad(pads, e.gdevice.which);
            track_overlay_event(e, overlay_in);
            mapper.on_event(e);
        }

        if (fab::overlay_toggle_requested(chord, overlay_in, dt)) {
            overlay_open = !overlay_open;
            fab::set_overlay_guest_paused(runner, overlay_open);
        }
        // Gamepad and keyboard navigation only while the overlay is open.
        ImGuiIO& io = ImGui::GetIO();
        const int nav = ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard;
        if (overlay_open) io.ConfigFlags = static_cast<ImGuiConfigFlags>(io.ConfigFlags | nav);
        else io.ConfigFlags = static_cast<ImGuiConfigFlags>(io.ConfigFlags & ~nav);

        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        const fab::GuestStatus st = runner.status();
        draw_status(st);
        if (overlay_open) {
            const fab::SettingsResult r = fab::draw_settings(settings);
            if (r == fab::SettingsResult::Closed) {
                overlay_open = false;
                fab::set_overlay_guest_paused(runner, false);
            } else if (r == fab::SettingsResult::Applied) {
                apply_video_config(win, ren, cfg.video);
            } else if (r == fab::SettingsResult::RestartRequired) {
                exit_code = 3;  // the launcher rebuilds and restarts
                quit = true;
            }
        }
        ImGui::Render();

        int w = 0, h = 0;
        SDL_GetWindowSize(win, &w, &h);
        mapper.set_window(cfg.video.layout, w, h);
        mapper.tick(dt);
        const fab::ScreenRects rc = fab::layout_screens(cfg.video.layout, w, h);
        SDL_SetRenderDrawColor(ren, 0x30, 0x30, 0x30, 0xFF);
        SDL_RenderClear(ren);
        SDL_SetRenderDrawColor(ren, 0x00, 0x00, 0x00, 0xFF);
        fill_screen(ren, rc.top);
        fill_screen(ren, rc.bottom);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), ren);
        SDL_RenderPresent(ren);
        if (!cfg.video.vsync) SDL_Delay(1);  // no vsync: avoid a 100% CPU spin
    }

    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    for (auto& kv : pads) SDL_CloseGamepad(kv.second);
    pads.clear();
    SDL_Quit();
    return exit_code;
}
