// Launcher look: palette, ImGui style, fonts and small widgets (written by qwen4-35b-a3b).
#pragma once

#include "imgui.h"

#include <filesystem>
#include <string>

namespace fab {

// ---- palette accessors (defined in theme.cpp) -------------------------------
ImVec4 col_bg();            // #1E1424 window background
ImVec4 col_card();          // #2B1D33 card / child background
ImVec4 col_accent();        // #B04A8C primary accent
ImVec4 col_accent_hover();  // #C95FA3
ImVec4 col_accent_active(); // #8E3A71
ImVec4 col_pink();          // #F2A7CF highlight / check mark
ImVec4 col_text();          // #F4EEF6 main text
ImVec4 col_dim();           // #A898B0 disabled / secondary text
ImVec4 col_error();         // #FF7A8A

// ---- theme ------------------------------------------------------------------
void apply_theme(ImGuiStyle& s);

struct Fonts {
    ImFont* body  = nullptr;
    ImFont* title = nullptr;
};

// Loads fonts/MPLUSRounded1c-Medium.ttf; falls back to the ImGui default font when it is missing.
Fonts load_fonts(ImGuiIO& io, const std::filesystem::path& font_file);

// ---- widgets ----------------------------------------------------------------
bool begin_card(const char* id, float width);
void end_card();

void draw_title(const Fonts& f, const char* text);
void draw_steps(int current);  // 1 Dump, 2 Language, 3 Play

bool big_button(const char* label, float width = 0.0f);
bool soft_button(const char* label, float width = 0.0f);

void progress_bar(float fraction, const char* overlay);

} // namespace fab
