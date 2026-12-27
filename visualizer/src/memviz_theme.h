#pragma once
// The look of the app: colours, fonts and small text helpers.
//
// The idea is a school notebook. The bar and the list of runs are the blue cover, the
// drawing is on squared paper with blue and green pens, the red pen marks mistakes and
// leaks, and the yellow highlighter shows what is selected.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "imgui.h"
#include <cfloat>
#include <cmath>
#include <initializer_list>
#include <string>

constexpr ImU32 Rgb(int r, int g, int b) { return IM_COL32(r, g, b, 255); }

const ImU32 COVER       = Rgb(30, 62, 140);   // notebook cover
const ImU32 COVER_LIGHT = Rgb(52, 88, 172);   // hovered things on the cover
const ImU32 COVER_TEXT  = Rgb(206, 219, 247);
const ImU32 PAPER       = Rgb(248, 250, 253);
const ImU32 PAPER_LINE  = Rgb(222, 232, 245); // the squares
const ImU32 WHITE       = Rgb(255, 255, 255);
const ImU32 INK         = Rgb(24, 34, 58);
const ImU32 PENCIL      = Rgb(84, 97, 122);   // secondary text, NULL
const ImU32 EDGE        = Rgb(196, 208, 227); // quiet borders
const ImU32 PEN_BLUE    = Rgb(26, 91, 214);   // next, left, right
const ImU32 PEN_GREEN   = Rgb(10, 122, 90);   // prev, parent
const ImU32 PEN_RED     = Rgb(200, 32, 44);   // mistakes and leaks
const ImU32 RED_PAPER   = Rgb(253, 232, 233);
const ImU32 GREEN_PAPER = Rgb(226, 244, 236);
const ImU32 MARKER      = Rgb(255, 222, 74);  // yellow highlighter
const ImU32 MARKER_SOFT = Rgb(255, 242, 178);
const ImU32 LABEL_PAPER = Rgb(226, 235, 252); // List, Tree and other owner blocks

struct Fonts {
    ImFont* text = nullptr;   // interface
    ImFont* bold = nullptr;   // titles and values
    ImFont* mono = nullptr;   // addresses and code
    ImFont* pen = nullptr;    // the red pen notes on the drawing
};

inline Fonts fonts;
inline float uiScale = 1.0f;  // 1.0 at 96 DPI, 1.5 at 150 % ...

const float SIZE_SMALL = 16.0f;
const float SIZE_TEXT = 18.0f;
const float SIZE_TITLE = 23.0f;

// A size in pixels on this screen.
inline float S(float size) { return std::floor(size * uiScale); }
inline ImVec2 S(float x, float y) { return ImVec2(S(x), S(y)); }

inline ImVec4 Color(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

// Loads the first font of the list that exists. ImGui reads the letters it needs
// when they are first used, so Greek works without listing its characters.
inline ImFont* LoadFont(std::initializer_list<const char*> files)
{
    char windows[MAX_PATH] = "C:\\Windows";
    GetWindowsDirectoryA(windows, sizeof(windows));
    for (const char* file : files) {
        const std::string path = std::string(windows) + "\\Fonts\\" + file;
        if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        if (ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str())) return font;
    }
    return nullptr;
}

inline void LoadFonts()
{
    fonts.text = LoadFont({ "segoeui.ttf", "arial.ttf" });
    if (!fonts.text) fonts.text = ImGui::GetIO().Fonts->AddFontDefault();
    fonts.bold = LoadFont({ "seguisb.ttf", "segoeuib.ttf", "arialbd.ttf" });
    fonts.mono = LoadFont({ "consola.ttf", "CascadiaMono.ttf", "cour.ttf" });
    fonts.pen = LoadFont({ "segoeprb.ttf", "segoepr.ttf" });
    if (!fonts.bold) fonts.bold = fonts.text;
    if (!fonts.mono) fonts.mono = fonts.text;
    if (!fonts.pen) fonts.pen = fonts.bold;
}

// Called at the start and when the window moves to a screen with another DPI.
inline void ApplyTheme(float scale)
{
    uiScale = scale;
    ImGuiStyle style;                       // start from the defaults, sizes must not add up
    ImGui::StyleColorsLight(&style);

    style.FontSizeBase = SIZE_TEXT;
    style.WindowPadding = ImVec2(16, 14);
    style.FramePadding = ImVec2(12, 6);
    style.ItemSpacing = ImVec2(8, 8);
    style.ScrollbarSize = 9;
    style.WindowRounding = 0;
    style.ChildRounding = 0;
    style.PopupRounding = 6;
    style.FrameRounding = 5;
    style.ScrollbarRounding = 6;
    style.WindowBorderSize = 0;
    style.ChildBorderSize = 0;
    style.PopupBorderSize = 1;
    style.CurveTessellationTol = 0.3f;      // smooth arrows
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = Color(INK);
    c[ImGuiCol_TextDisabled] = Color(PENCIL);
    c[ImGuiCol_WindowBg] = Color(PAPER);
    c[ImGuiCol_ChildBg] = Color(WHITE);
    c[ImGuiCol_PopupBg] = Color(WHITE);
    c[ImGuiCol_Border] = Color(EDGE);
    c[ImGuiCol_FrameBg] = Color(WHITE);
    c[ImGuiCol_Button] = Color(LABEL_PAPER);
    c[ImGuiCol_ButtonHovered] = Color(Rgb(206, 220, 248));
    c[ImGuiCol_ButtonActive] = Color(Rgb(184, 204, 243));
    c[ImGuiCol_Header] = Color(MARKER_SOFT);
    c[ImGuiCol_HeaderHovered] = Color(LABEL_PAPER);
    c[ImGuiCol_HeaderActive] = Color(MARKER_SOFT);
    c[ImGuiCol_Separator] = Color(EDGE);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = Color(EDGE);
    c[ImGuiCol_ScrollbarGrabHovered] = Color(Rgb(150, 168, 200));
    c[ImGuiCol_ScrollbarGrabActive] = Color(PENCIL);
    c[ImGuiCol_TextSelectedBg] = Color(MARKER);
    c[ImGuiCol_NavCursor] = Color(PEN_BLUE);
    ImGui::GetStyle() = style;
}

// ---------------------------------------------------------------- text helpers

inline float TextWidth(ImFont* font, float size, const std::string& text)
{
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x;
}

// Cuts a text that is too wide and ends it with "...".
inline std::string FitText(ImFont* font, float size, float width, const std::string& text)
{
    if (TextWidth(font, size, text) <= width) return text;
    const float room = width - TextWidth(font, size, "...");
    if (room <= 0) return "";
    const char* end = text.c_str();
    font->CalcTextSizeA(size, room, 0.0f, text.c_str(), nullptr, &end);
    return std::string(text.c_str(), end) + "...";
}

// "1 block", "3 blocks"
inline std::string Count(size_t n, const char* thing)
{
    return std::to_string(n) + " " + thing + (n == 1 ? "" : "s");
}

inline void TextIn(ImFont* font, float size, ImU32 color, const std::string& text)
{
    ImGui::PushFont(font, size);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

inline void WrappedIn(ImFont* font, float size, ImU32 color, const std::string& text)
{
    ImGui::PushTextWrapPos(0.0f);
    TextIn(font, size, color, text);
    ImGui::PopTextWrapPos();
}
