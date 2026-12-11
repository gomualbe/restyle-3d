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

namespace {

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

int run_window(const fab::Config& cfg, fab::GuestRunner& runner) {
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

    bool quit = false;
    Uint64 last_ns = SDL_GetTicksNS();
    while (!quit) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT) quit = true;
            if (e.type == SDL_EVENT_GAMEPAD_ADDED) open_pad(pads, e.gdevice.which);
            if (e.type == SDL_EVENT_GAMEPAD_REMOVED) close_pad(pads, e.gdevice.which);
            mapper.on_event(e);
        }
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        const fab::GuestStatus st = runner.status();
        draw_status(st);
        ImGui::Render();

        int w = 0, h = 0;
        SDL_GetWindowSize(win, &w, &h);
        mapper.set_window(cfg.video.layout, w, h);
        const Uint64 now_ns = SDL_GetTicksNS();
        mapper.tick((double)(now_ns - last_ns) / 1e9);
        last_ns = now_ns;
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
    return 0;
}
