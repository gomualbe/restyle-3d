// Launcher look (written by qwen4-35b-a3b; font path conversion fixed by hand).
#include "launcher/theme.hpp"

#include "platform/utf8path.hpp"

namespace fab {
namespace {

// #RRGGBB -> ImVec4(r,g,b,1)
ImVec4 hx(unsigned rgb)
{
    const float r = static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f;
    const float g = static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f;
    const float b = static_cast<float>(rgb & 0xFFu) / 255.0f;
    return ImVec4(r, g, b, 1.0f);
}

constexpr unsigned kBgHex            = 0x1E1424u;
constexpr unsigned kCardHex          = 0x2B1D33u;
constexpr unsigned kAccentHex        = 0xB04A8Cu;
constexpr unsigned kAccentHoverHex   = 0xC95FA3u;
constexpr unsigned kAccentActiveHex  = 0x8E3A71u;
constexpr unsigned kPinkHex          = 0xF2A7CFu;
constexpr unsigned kTextHex          = 0xF4EEF6u;
constexpr unsigned kDimHex           = 0xA898B0u;
constexpr unsigned kErrorHex         = 0xFF7A8Au;

// lightened card tones
constexpr unsigned kFrameBgHex       = 0x3A2844u;
constexpr unsigned kFrameHoverHex    = 0x46304Fu;
constexpr unsigned kFrameActiveHex   = 0x4F3659u;
constexpr unsigned kSeparatorHex     = 0x4A3654u;

} // namespace

ImVec4 col_bg()            { return hx(kBgHex); }
ImVec4 col_card()          { return hx(kCardHex); }
ImVec4 col_accent()        { return hx(kAccentHex); }
ImVec4 col_accent_hover()  { return hx(kAccentHoverHex); }
ImVec4 col_accent_active() { return hx(kAccentActiveHex); }
ImVec4 col_pink()          { return hx(kPinkHex); }
ImVec4 col_text()          { return hx(kTextHex); }
ImVec4 col_dim()           { return hx(kDimHex); }
ImVec4 col_error()         { return hx(kErrorHex); }

void apply_theme(ImGuiStyle& s)
{
    s.WindowRounding      = 12.0f;
    s.ChildRounding       = 12.0f;
    s.FrameRounding       = 10.0f;
    s.GrabRounding        = 10.0f;
    s.PopupRounding       = 10.0f;
    s.ScrollbarRounding   = 10.0f;

    s.WindowPadding       = ImVec2(24.0f, 24.0f);
    s.FramePadding        = ImVec2(16.0f, 10.0f);
    s.ItemSpacing         = ImVec2(12.0f, 12.0f);

    s.WindowBorderSize    = 0.0f;
    s.ChildBorderSize     = 0.0f;
    s.FrameBorderSize     = 0.0f;

    const ImVec4 bg       = col_bg();
    const ImVec4 card     = col_card();
    const ImVec4 accent   = col_accent();
    const ImVec4 hover    = col_accent_hover();
    const ImVec4 active   = col_accent_active();
    const ImVec4 pink     = col_pink();
    const ImVec4 text     = col_text();
    const ImVec4 dim      = col_dim();

    const ImVec4 frame_bg       = hx(kFrameBgHex);
    const ImVec4 frame_hover    = hx(kFrameHoverHex);
    const ImVec4 frame_active   = hx(kFrameActiveHex);
    const ImVec4 separator      = hx(kSeparatorHex);

    s.Colors[ImGuiCol_WindowBg]          = bg;
    s.Colors[ImGuiCol_ChildBg]           = card;
    s.Colors[ImGuiCol_PopupBg]           = card;

    s.Colors[ImGuiCol_Text]              = text;
    s.Colors[ImGuiCol_TextDisabled]      = dim;

    s.Colors[ImGuiCol_Button]            = accent;
    s.Colors[ImGuiCol_ButtonHovered]     = hover;
    s.Colors[ImGuiCol_ButtonActive]      = active;

    s.Colors[ImGuiCol_FrameBg]           = frame_bg;
    s.Colors[ImGuiCol_FrameBgHovered]    = frame_hover;
    s.Colors[ImGuiCol_FrameBgActive]     = frame_active;

    s.Colors[ImGuiCol_PlotHistogram]         = accent;
    s.Colors[ImGuiCol_PlotHistogramHovered]  = pink;

    ImVec4 header = accent;
    header.w = 0.6f;
    s.Colors[ImGuiCol_Header]          = header;
    s.Colors[ImGuiCol_HeaderHovered]   = hover;
    s.Colors[ImGuiCol_HeaderActive]    = active;

    s.Colors[ImGuiCol_CheckMark]       = pink;
    s.Colors[ImGuiCol_SliderGrab]      = accent;
    s.Colors[ImGuiCol_SliderGrabActive]= pink;
    s.Colors[ImGuiCol_Separator]       = separator;

    s.Colors[ImGuiCol_TitleBg]         = card;
    s.Colors[ImGuiCol_TitleBgActive]   = card;

    s.Colors[ImGuiCol_Tab]             = frame_bg;
    s.Colors[ImGuiCol_TabHovered]      = hover;
    s.Colors[ImGuiCol_TabSelected]     = accent;

    s.Colors[ImGuiCol_ScrollbarBg]     = bg;
    s.Colors[ImGuiCol_ScrollbarGrab]   = separator;
}

Fonts load_fonts(ImGuiIO& io, const std::filesystem::path& font_file)
{
    Fonts f;

    std::error_code ec;
    const bool exists = std::filesystem::exists(font_file, ec);

    if (exists && !ec) {
        // ImGui opens files from UTF-8 names (hand fix: path::string() is the ANSI code page).
        const std::string utf8 = path_to_utf8(font_file);
        f.body  = io.Fonts->AddFontFromFileTTF(utf8.c_str(), 18.0f);
        f.title = f.body; // same face, sized via PushFont()
    }

    if (f.body == nullptr) {
        f.body  = io.Fonts->AddFontDefault();
        f.title = f.body;
    }

    ImGui::GetStyle().FontSizeBase = 18.0f;
    return f;
}

bool begin_card(const char* id, float width)
{
    const float avail = ImGui::GetContentRegionAvail().x;
    const float w     = (width < avail) ? width : avail;

    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - w) * 0.5f);

    return ImGui::BeginChild(id, ImVec2(w, 0.0f),
                             ImGuiChildFlags_AutoResizeY |
                             ImGuiChildFlags_AlwaysUseWindowPadding);
}

void end_card()
{
    ImGui::EndChild();
}

void draw_title(const Fonts& f, const char* text)
{
    ImGui::PushFont(f.title, 30.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, col_pink());
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void draw_steps(int current)
{
    static const char* kLabels[3] = { "1  Dump", "2  Language", "3  Play" };
    constexpr float    kSepW      = 40.0f;

    float total = 0.0f;
    for (int i = 0; i < 3; ++i)
        total += ImGui::CalcTextSize(kLabels[i]).x;
    total += kSepW * 2.0f; // two separators

    const float avail = ImGui::GetContentRegionAvail().x;
    if (total < avail)
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - total) * 0.5f);

    auto* dl = ImGui::GetWindowDrawList();

    for (int i = 1; i <= 3; ++i) {
        const ImVec4 color = (i < current) ? col_pink()
                           : (i == current) ? col_text()
                                            : col_dim();

        ImGui::TextColored(color, "%s", kLabels[i - 1]);

        if (i != 3) {
            ImGui::SameLine(0.0f, 0.0f);  // hand fix: keep the row on one line
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float  y = p.y + ImGui::GetTextLineHeight() * 0.5f;
            dl->AddLine(ImVec2(p.x + 8.0f, y), ImVec2(p.x + 32.0f, y),
                        ImGui::GetColorU32((i < current) ? col_pink() : col_dim()),
                        2.0f);
            ImGui::Dummy(ImVec2(kSepW, ImGui::GetTextLineHeight()));
            ImGui::SameLine(0.0f, 0.0f);
        }
    }
}

bool big_button(const char* label, float width)
{
    return ImGui::Button(label, ImVec2(width, 44.0f));
}

bool soft_button(const char* label, float width)
{
    const ImVec4 base   = hx(kFrameBgHex);
    const ImVec4 hover  = hx(kFrameHoverHex);
    const ImVec4 active = hx(kFrameActiveHex);

    ImGui::PushStyleColor(ImGuiCol_Button,        base);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,  active);

    const bool pressed = ImGui::Button(label, ImVec2(width, 40.0f));

    ImGui::PopStyleColor(3);
    return pressed;
}

void progress_bar(float fraction, const char* overlay)
{
    if (fraction < 0.0f) fraction = 0.0f;
    if (fraction > 1.0f) fraction = 1.0f;

    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 14.0f);
    ImGui::ProgressBar(fraction, ImVec2(-1.0f, 28.0f), overlay);
    ImGui::PopStyleVar();
}

} // namespace fab
