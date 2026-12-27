#pragma once
// Everything on the screen: the top bar, the saved runs, the paper and the details.

#include "memviz_app.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

// ---------------------------------------------------------------- small pieces

inline void DrawCheck(ImDrawList* dl, ImVec2 center, float size, ImU32 color)
{
    const ImVec2 points[3] = { ImVec2(center.x - size * 0.5f, center.y), ImVec2(center.x - size * 0.12f, center.y + size * 0.38f),
                               ImVec2(center.x + size * 0.55f, center.y - size * 0.42f) };
    dl->AddPolyline(points, 3, color, std::max(1.5f, size * 0.17f));
}

inline void DrawCross(ImDrawList* dl, ImVec2 center, float size, ImU32 color)
{
    const float r = size * 0.4f, thickness = std::max(1.5f, size * 0.17f);
    dl->AddLine(ImVec2(center.x - r, center.y - r), ImVec2(center.x + r, center.y + r), color, thickness);
    dl->AddLine(ImVec2(center.x - r, center.y + r), ImVec2(center.x + r, center.y - r), color, thickness);
}

inline bool ColoredButton(const char* label, ImU32 fill, ImU32 hover, ImU32 text, ImFont* font)
{
    ImGui::PushStyleColor(ImGuiCol_Button, fill);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, hover);
    ImGui::PushStyleColor(ImGuiCol_Text, text);
    ImGui::PushFont(font, 0.0f);
    const bool clicked = ImGui::Button(label);
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
    return clicked;
}

inline bool MainButton(const char* label)
{
    return ColoredButton(label, MARKER, Rgb(255, 234, 130), INK, fonts.bold);
}

// One of a small group of buttons where only one is chosen.
inline bool Choice(const char* label, bool chosen)
{
    return ColoredButton(label, chosen ? COVER : WHITE, chosen ? COVER : LABEL_PAPER, chosen ? WHITE : INK, chosen ? fonts.bold : fonts.text);
}

inline void Tooltip(const char* text)
{
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text);
}

inline void PickAndOpen(App& app)
{
    app.OpenFiles(ProgramRunner::PickSources(ImGui::GetMainViewport()->PlatformHandle));
}

inline std::string TimeAgo(std::int64_t when)
{
    const std::int64_t seconds = static_cast<std::int64_t>(std::time(nullptr)) - when;
    if (seconds < 60) return "just now";
    if (seconds < 3600) return std::to_string(seconds / 60) + " min ago";
    if (seconds < 24 * 3600) return Count(static_cast<size_t>(seconds / 3600), "hour") + " ago";
    return Count(static_cast<size_t>(seconds / (24 * 3600)), "day") + " ago";
}

inline std::string SourceText(const std::string& file, int line)
{
    return file.substr(file.find_last_of("/\\") + 1) + ", line " + std::to_string(line);
}

// ---------------------------------------------------------------- top bar

struct Status { std::string text; ImU32 fill, color; };

inline bool IsCrash(int exitCode) { return static_cast<unsigned>(exitCode) >= 0xC0000000u; }

inline std::string CrashReason(int exitCode)
{
    switch (static_cast<unsigned>(exitCode)) {
    case 0xC0000005u: return "it used memory that is not its own, probably through a bad pointer";
    case 0xC00000FDu: return "too many nested calls, probably endless recursion";
    case 0xC0000374u: return "it damaged the heap, for example with a double free";
    case 0xC0000094u: return "it divided by zero";
    }
    char code[32];
    std::snprintf(code, sizeof(code), "error 0x%08X", static_cast<unsigned>(exitCode));
    return code;
}

inline Status ProgramStatus(const App& app)
{
    const std::string name = app.ProgramName();
    if (!app.notice.empty()) return { app.notice, MARKER_SOFT, INK };
    switch (app.runner.State()) {
    case RunnerState::Idle:          return { "", COVER, WHITE };
    case RunnerState::Compiling:     return { "Compiling " + name + ".c", COVER_LIGHT, WHITE };
    case RunnerState::CompileFailed: return { name + ".c did not compile", RED_PAPER, PEN_RED };
    case RunnerState::Running:       return { name + " is running in its own window", COVER_LIGHT, WHITE };
    case RunnerState::Finished:      break;
    }
    if (app.stopped) return { "You stopped " + name, COVER_LIGHT, WHITE };
    const int code = app.runner.ExitCode();
    if (IsCrash(code)) return { name + " crashed: " + CrashReason(code), RED_PAPER, PEN_RED };
    if (app.noData) return { name + " finished, but never used malloc or TRACK_PTR", MARKER_SOFT, INK };
    return { name + " finished" + (code != 0 ? " with code " + std::to_string(code) : ""), GREEN_PAPER, PEN_GREEN };
}

// A label with round ends. Cut to 'room' pixels, the tooltip has all of it.
inline void StatusLabel(const Status& status, float room)
{
    const float size = S(SIZE_SMALL), pad = S(12.0f), height = ImGui::GetFrameHeight();
    const std::string text = FitText(fonts.bold, size, room - 2 * pad, status.text);
    if (text.empty()) return;
    const ImVec2 at = ImGui::GetCursorScreenPos(), box(TextWidth(fonts.bold, size, text) + 2 * pad, height);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, ImVec2(at.x + box.x, at.y + box.y), status.fill, height / 2);
    dl->AddText(fonts.bold, size, ImVec2(at.x + pad, at.y + (height - size) / 2), status.color, text.c_str());
    ImGui::Dummy(box);
    if (text != status.text) Tooltip(status.text.c_str());
}

inline void TopBar(App& app)
{
    const ImVec2 bar = ImGui::GetWindowSize();
    ImGui::SetCursorPos(ImVec2(S(20.0f), (bar.y - S(26.0f)) / 2 - S(1.0f)));
    TextIn(fonts.bold, 26.0f, WHITE, "MemViz");

    const auto nextTo = [&](float space) { // the next thing on the bar, in the middle of its height
        ImGui::SameLine(0, space);
        ImGui::SetCursorPosY(std::floor((bar.y - ImGui::GetFrameHeight()) / 2));
    };
    nextTo(S(24.0f));
    if (app.Busy()) {
        if (ColoredButton("Stop", WHITE, RED_PAPER, PEN_RED, fonts.bold)) app.Stop();
    }
    else {
        if (MainButton("Open C file")) PickAndOpen(app);
        Tooltip("Compiles and runs your .c file, then draws its memory.\nYou can also drop the file on this window.");
        if (app.CanRunAgain()) {
            nextTo(S(8.0f));
            if (ColoredButton("Run again", COVER_LIGHT, Rgb(74, 111, 196), WHITE, fonts.text)) app.RunAgain();
        }
    }

    const RunnerState state = app.runner.State();
    const bool warnings = (state == RunnerState::Running || state == RunnerState::Finished) && !app.runner.Output().empty();
    const bool errors = state == RunnerState::CompileFailed && !app.showOutput;
    const char* outputLabel = warnings ? "Compiler warnings" : errors ? "Show errors" : "";
    const float outputWidth = warnings || errors ? TextWidth(fonts.text, S(SIZE_TEXT), outputLabel) + S(32.0f) : 0.0f;

    const Status status = ProgramStatus(app);
    if (!status.text.empty()) {
        nextTo(S(14.0f));
        StatusLabel(status, bar.x - S(14.0f) - outputWidth - ImGui::GetCursorPosX());
    }
    if (outputWidth > 0) {
        nextTo(S(8.0f));
        if (ColoredButton(outputLabel, COVER_LIGHT, Rgb(74, 111, 196), WHITE, fonts.text)) app.showOutput = !app.showOutput;
    }
}

// ---------------------------------------------------------------- saved runs

struct RunMark { std::string text; bool bad, good; };

inline RunMark MarkOf(const App& app, const SavedRun& run)
{
    if (run.nodesLog.empty()) return { "pointers", false, false };
    const auto found = app.summaries.find(run.nodesLog);
    if (found == app.summaries.end()) return { "", false, false };
    const RunSummary& s = found->second;
    if (s.state == "crashed") return { "crashed", true, false };
    if (s.state == "running") return { "not ended", false, false };
    if (s.left > 0) return { Count(s.left, "leak"), true, false };
    return { "no leaks", false, true };
}

inline void DrawRunMark(const RunMark& mark, float right, float y, bool chosen)
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = mark.bad ? fonts.bold : fonts.text;
    const float size = S(15.0f), left = right - TextWidth(font, size, mark.text);
    if (mark.bad)
        dl->AddRectFilled(ImVec2(left - S(7.0f), y - S(2.0f)), ImVec2(right + S(7.0f), y + size + S(2.0f)), PEN_RED, S(4.0f));
    if (mark.good)
        DrawCheck(dl, ImVec2(left - S(10.0f), y + size / 2), S(10.0f), chosen ? PEN_GREEN : COVER_TEXT);
    dl->AddText(font, size, ImVec2(left, y), mark.bad ? WHITE : chosen ? PENCIL : COVER_TEXT, mark.text.c_str());
}

// The open run looks like the white name label on the cover of a notebook.
// Returns true if the student wants to delete it.
inline bool RunRow(App& app, const SavedRun& run)
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool chosen = SamePath(run.program, app.open.program);
    const ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, S(56.0f)), end(at.x + size.x, at.y + size.y);

    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(at, end);
    const ImVec2 cross(end.x - S(17.0f), at.y + S(16.0f));
    const float crossSize = S(12.0f);
    bool deleted = false, onCross = false;

    // before the row, because the first item under the mouse gets the click
    if (hovered) {
        ImGui::SetCursorScreenPos(ImVec2(cross.x - crossSize, cross.y - crossSize));
        deleted = ImGui::InvisibleButton("delete", ImVec2(2 * crossSize, 2 * crossSize));
        onCross = ImGui::IsItemHovered();
        Tooltip("Remove this run from the list. Your program stays.");
        ImGui::SetCursorScreenPos(at);
    }
    if (ImGui::InvisibleButton("run", size)) {
        app.showOutput = false;
        app.Choose(run);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", Utf8(run.program).c_str());

    if (chosen) dl->AddRectFilled(at, end, WHITE, S(4.0f));
    else if (hovered) dl->AddRectFilled(at, end, COVER_LIGHT, S(4.0f));

    const float x = at.x + S(12.0f), right = end.x - S(14.0f), nameSize = S(19.0f), y = at.y + S(32.0f);
    const std::string name = FitText(fonts.bold, nameSize, right - x - (hovered ? S(20.0f) : 0.0f), run.name);
    dl->AddText(fonts.bold, nameSize, ImVec2(x, at.y + S(6.0f)), chosen ? COVER : WHITE, name.c_str());
    dl->AddText(fonts.text, S(15.0f), ImVec2(x, y), chosen ? PENCIL : COVER_TEXT, TimeAgo(run.modified).c_str());
    DrawRunMark(MarkOf(app, run), right, y, chosen);
    if (onCross) dl->AddCircleFilled(cross, crossSize, RED_PAPER);
    if (hovered) DrawCross(dl, cross, S(11.0f), onCross ? PEN_RED : chosen ? PENCIL : COVER_TEXT);
    return deleted;
}

inline void RunsPanel(App& app)
{
    TextIn(fonts.text, SIZE_SMALL, COVER_TEXT, "Saved runs");
    if (app.runs.empty()) {
        WrappedIn(fonts.text, SIZE_SMALL, COVER_TEXT, "Every program you run is kept here, so you can go back to it.");
        return;
    }

    int toDelete = -1;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, S(4.0f, 4.0f));
    for (size_t i = 0; i < app.runs.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (RunRow(app, app.runs[i])) toDelete = static_cast<int>(i);
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    if (toDelete >= 0) {
        const SavedRun run = app.runs[toDelete]; // a copy: deleting reloads the list
        app.Delete(run);
    }
}

// ---------------------------------------------------------------- compiler messages

// "list.c:12:5: error: expected ';'" -> "list.c, line 12: expected ';'"
inline std::string FirstError(const std::string& output)
{
    const std::string mark = ": error: ";
    const size_t error = output.find(mark);
    if (error == std::string::npos) return "";
    const size_t begin = output.rfind('\n', error) + 1; // npos + 1 is 0, the first line
    const size_t text = error + mark.size();
    const std::string place = output.substr(begin, error - begin);
    const std::string message = output.substr(text, output.find('\n', text) - text);

    const size_t column = place.rfind(':');
    const size_t line = column == std::string::npos || column == 0 ? std::string::npos : place.rfind(':', column - 1);
    if (line == std::string::npos) return place + ": " + message;
    return place.substr(0, line) + ", line " + place.substr(line + 1, column - line - 1) + ": " + message;
}

inline void OutputPanel(App& app)
{
    const bool failed = app.runner.State() == RunnerState::CompileFailed;
    std::string output = app.runner.Output();
    TextIn(fonts.bold, SIZE_TITLE, failed ? PEN_RED : INK, failed ? app.ProgramName() + ".c did not compile" : "Compiler warnings");

    const std::string first = FirstError(output);
    if (!first.empty()) {
        WrappedIn(fonts.bold, SIZE_TEXT, INK, first);
        WrappedIn(fonts.text, SIZE_TEXT, PENCIL, "Fix this one first and run again. Other errors often come from it.");
    }
    else if (!failed) {
        WrappedIn(fonts.text, SIZE_TEXT, PENCIL, "The program can run, but these lines may have mistakes.");
    }
    ImGui::Spacing();

    const float buttons = ImGui::GetFrameHeightWithSpacing() + S(6.0f);
    ImGui::PushFont(fonts.mono, 16.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::InputTextMultiline("##output", &output[0], output.size() + 1, ImVec2(-FLT_MIN, ImGui::GetContentRegionAvail().y - buttons),
                              ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap);
    ImGui::PopStyleVar();
    ImGui::PopFont();

    ImGui::BeginDisabled(!app.CanRunAgain());
    if (MainButton("Run again")) app.RunAgain();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Copy text")) ImGui::SetClipboardText(output.c_str());
    ImGui::SameLine();
    if (ImGui::Button("Close")) app.showOutput = false;
}

// ---------------------------------------------------------------- empty states

// A list of three nodes, drawn like a real one, to show what the paper is for.
struct Example {
    MemLog log;
    Scene scene;

    Example()
    {
        for (int i = 0; i < 3; ++i) {
            MemBlock b;
            b.id = i + 1;
            b.addr = 0x2A00 + static_cast<uint64_t>(i) * 0x20;
            b.size = 16;
            b.type = "Node";
            b.bytes.assign(16, 0);
            b.bytes[0] = static_cast<unsigned char>(10 * (i + 1));
            const uint64_t next = i < 2 ? b.addr + 0x20 : 0;
            std::memcpy(&b.bytes[8], &next, 8);
            log.byAddr[b.addr] = i;
            log.blocks.push_back(b);
        }
        log.state = "running";
        scene = SceneBuilder(log, Analyze(log, ViewMode::List), 900.0f).Build();
    }
};

// A white sheet in the middle of the paper, 'share' of the free space goes above it.
// Its height is not known before it is drawn, so the one of the last frame is used.
inline void BeginSheet(float width, float share)
{
    static float height = 0;
    const ImVec2 min = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    const float w = std::min(S(width), size.x - S(32.0f));
    ImGui::SetCursorScreenPos(ImVec2(min.x + (size.x - w) / 2, min.y + std::max(S(16.0f), (size.y - height) * share)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, S(26.0f, 22.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, S(8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::BeginChild("sheet", ImVec2(w, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    height = ImGui::GetWindowSize().y;
}

inline void EndSheet()
{
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
}

// A line of code with a button to copy it.
inline void Snippet(const char* code)
{
    const float height = ImGui::GetFrameHeight(); // the same as the button next to it
    ImGui::PushFont(fonts.mono, 16.0f);
    const ImVec2 at = ImGui::GetCursorScreenPos(), text = ImGui::CalcTextSize(code), size(text.x + S(20.0f), height);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), LABEL_PAPER, S(4.0f));
    dl->AddText(ImVec2(at.x + S(10.0f), at.y + (size.y - text.y) / 2), INK, code);
    ImGui::Dummy(size);
    ImGui::PopFont();
    ImGui::SameLine();
    if (ImGui::Button("Copy")) ImGui::SetClipboardText(code);
}

inline void WelcomeSheet(App& app)
{
    BeginSheet(570.0f, 0.75f);
    TextIn(fonts.bold, 26.0f, INK, "Open a C file to see its memory");
    WrappedIn(fonts.text, SIZE_TEXT, PENCIL, "MemViz compiles it, runs it and draws its pointers, linked lists and trees. Your code needs no changes.");
    ImGui::Spacing();
    if (MainButton("Open C file")) PickAndOpen(app);
    ImGui::SameLine(0, S(14.0f));
    ImGui::AlignTextToFramePadding();
    TextIn(fonts.text, SIZE_TEXT, PENCIL, "or drop it on this window");
    ImGui::Dummy(S(0, 4.0f));
    ImGui::Separator();
    ImGui::Dummy(S(0, 4.0f));
    WrappedIn(fonts.text, SIZE_TEXT, INK, "Do you run your code somewhere else, like VS Code? Copy the headers from the tracker folder next to it, add this after your other includes and run it. It appears here by itself.");
    Snippet("#include \"tracker2nd.h\"");
    EndSheet();
}

inline void WelcomePaper(App& app, ImVec2 min, ImVec2 size)
{
    static const Example example;
    Paper paper{ ImGui::GetWindowDrawList(), min, size, View() };
    const ImVec2 content = example.scene.size;
    paper.view.zoom = std::min(uiScale, size.x / (content.x + 60.0f));
    paper.view.center = ImVec2(content.x / 2, content.y / 2 + size.y * 0.34f / paper.view.zoom);
    SceneDrawer(paper, example.scene, example.log, -1).Draw(false);
    WelcomeSheet(app);
}

// The open run has nothing to draw: say why, and what to do about it.
inline void NothingToDraw(const App& app)
{
    const OpenRun& open = app.open;
    const std::string name = Utf8(open.program.stem());
    BeginSheet(520.0f, 0.42f);
    if (!open.Has()) {
        TextIn(fonts.bold, SIZE_TITLE, INK, "Nothing to draw");
        WrappedIn(fonts.text, SIZE_TEXT, PENCIL, name + " ended without calling malloc. To follow a pointer, add this line after you set it, with the name of your pointer:");
        Snippet("TRACK_PTR(p);");
    }
    else if (!open.Ended()) {
        TextIn(fonts.bold, SIZE_TITLE, INK, "Nothing is allocated right now");
        WrappedIn(fonts.text, SIZE_TEXT, PENCIL, name + " has not ended. New blocks appear here when it calls malloc.");
    }
    else {
        TextIn(fonts.bold, SIZE_TITLE, PEN_GREEN, "No leaks");
        WrappedIn(fonts.text, SIZE_TEXT, INK, name + " freed all " + Count(open.log.allocs, "block") + ", so there is nothing left to draw.");
        ImGui::Spacing();
        WrappedIn(fonts.text, SIZE_TEXT, PENCIL, "To see your list or tree, pause the program before it frees the memory and run it again:");
        Snippet("MEMVIZ_SNAPSHOT(); getchar();");
    }
    EndSheet();
}

// ---------------------------------------------------------------- the paper

inline void ZoomButtons(View& view, ImVec2 min, ImVec2 size, ImVec2 content)
{
    char percent[16];
    std::snprintf(percent, sizeof(percent), "%d%%", static_cast<int>(std::lround(view.goalZoom / uiScale * 100)));

    const float h = ImGui::GetFrameHeight(), number = S(56.0f), all = S(88.0f), pad = S(4.0f), padY = ImGui::GetStyle().FramePadding.y;
    const float width = 2 * h + number + all + 2 * pad;
    const ImVec2 end(min.x + size.x - S(12.0f), min.y + size.y - S(12.0f)), at(end.x - width, end.y - h - 2 * pad);

    // a window of its own, so that it is on top of the paper
    ImGui::SetCursorScreenPos(at);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, S(7.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::BeginChild("zoom", ImVec2(end.x - at.x, end.y - at.y), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(3);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, padY));
    ImGui::PushStyleColor(ImGuiCol_Button, WHITE);
    if (ImGui::Button("-", ImVec2(h, h))) view.ZoomAt(ImVec2(0, 0), 1 / 1.25f);
    Tooltip("Zoom out (mouse wheel)");
    ImGui::SameLine();
    const ImVec2 numberAt = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddText(ImVec2(numberAt.x + (number - ImGui::CalcTextSize(percent).x) / 2, numberAt.y + padY), INK, percent);
    ImGui::Dummy(ImVec2(number, h));
    ImGui::SameLine();
    if (ImGui::Button("+", ImVec2(h, h))) view.ZoomAt(ImVec2(0, 0), 1.25f);
    Tooltip("Zoom in (mouse wheel)");
    ImGui::SameLine();
    if (ImGui::Button("Show all", ImVec2(all, h))) view.Fit(content, size, false);
    Tooltip("Fit everything in the window (F)");
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImGui::EndChild();
}

inline void BlockTooltip(const OpenRun& open, int block)
{
    const MemBlock& b = open.log.blocks[block];
    ImGui::BeginTooltip();
    TextIn(fonts.bold, SIZE_TEXT, INK, BlockId(b) + "  " + BlockName(b));
    TextIn(fonts.mono, SIZE_SMALL, PENCIL, AddrText(b.addr));
    TextIn(fonts.text, SIZE_SMALL, PENCIL, Count(b.size, "byte") + ", " + SourceText(b.file, b.line));
    ImGui::EndTooltip();
}

struct PaperMouse { bool hovered, clicked; };

// Drag to move, wheel to zoom, click to select.
inline PaperMouse PaperInput(View& view, ImVec2 min, ImVec2 size, ImVec2 content)
{
    ImGui::SetCursorScreenPos(min);
    ImGui::InvisibleButton("paper", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    const ImGuiIO& io = ImGui::GetIO();
    const bool hovered = ImGui::IsItemHovered();
    const bool dragged = io.MouseDragMaxDistanceSqr[0] > io.MouseDragThreshold * io.MouseDragThreshold;
    const bool clicked = ImGui::IsItemDeactivated() && hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !dragged;

    if (ImGui::IsItemActive() && (dragged || ImGui::IsMouseDown(ImGuiMouseButton_Middle))) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) view.Pan(io.MouseDelta);
    }
    if (hovered && io.MouseWheel != 0)
        view.ZoomAt(ImVec2(io.MousePos.x - min.x - size.x / 2, io.MousePos.y - min.y - size.y / 2), std::pow(1.18f, io.MouseWheel));
    if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F, false)) view.Fit(content, size, false);
    return { hovered, clicked };
}

inline void RunPaper(App& app, ImVec2 min, ImVec2 size)
{
    static ImVec2 lastSize;
    app.SetRowWidth(size.x / (0.7f * uiScale)); // rows that fit at a zoom of 70 %
    OpenRun& open = app.open;
    View& view = open.CurrentView();
    const ImVec2 content = open.showPointers ? PointerPage(open.steps.size()).Size() : open.scene.size;
    const bool resized = lastSize.x != size.x || lastSize.y != size.y;
    lastSize = size;
    view.canvas = size;
    if (!view.touched) view.Fit(content, size, open.fitNow || resized);
    open.fitNow = false;
    const PaperMouse mouse = PaperInput(view, min, size, content);
    view.Update(ImGui::GetIO().DeltaTime);

    const Paper paper{ ImGui::GetWindowDrawList(), min, size, view };
    int under = -1;
    if (open.showPointers) {
        under = DrawPointers(paper, open.steps, open.selectedStep, mouse.hovered);
        if (mouse.clicked) open.selectedStep = under;
    }
    else {
        under = SceneDrawer(paper, open.scene, open.log, open.selectedBlock).Draw(mouse.hovered);
        if (mouse.clicked) open.selectedBlock = under;
        if (under >= 0) BlockTooltip(open, under);
    }
    if (under >= 0 && !ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ZoomButtons(view, min, size, content);
}

// What to draw: pointers or structures, and how to read the structures.
inline void PaperBar(App& app)
{
    OpenRun& open = app.open;
    ImGui::SetCursorPos(ImVec2(S(14.0f), (ImGui::GetWindowSize().y - ImGui::GetFrameHeight()) / 2));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, S(4.0f, 0));

    if (open.hasNodes && !open.steps.empty()) {
        if (Choice("Structures", !open.showPointers)) open.showPointers = false;
        ImGui::SameLine();
        if (Choice("Pointers", open.showPointers)) open.showPointers = true;
        ImGui::SameLine(0, S(22.0f));
    }

    ImGui::AlignTextToFramePadding();
    if (open.showPointers) {
        TextIn(fonts.text, SIZE_TEXT, PENCIL, "One step for every TRACK_PTR");
    }
    else {
        TextIn(fonts.text, SIZE_TEXT, PENCIL, "Show as");
        ImGui::SameLine(0, S(6.0f));
        ImGui::Dummy(ImVec2(0, 0));
        const struct { const char* label; ViewMode mode; const char* help; } choices[] = {
            { "Auto", ViewMode::Auto, "MemViz decides from the pointers in the nodes" },
            { "List", ViewMode::List, "Follow only the first pointer of every node" },
            { "Tree", ViewMode::Tree, "Draw all the pointers of a node as children" },
        };
        for (const auto& choice : choices) {
            ImGui::SameLine();
            if (Choice(choice.label, open.mode == choice.mode)) app.SetMode(choice.mode);
            Tooltip(choice.help);
        }
    }
    ImGui::PopStyleVar();
}

// ---------------------------------------------------------------- legend

enum class LegendMark { Link, Back, Null, Unset, Invalid, Leak };
struct LegendItem { LegendMark mark; const char* text; };

// Only the symbols that are on the paper.
inline std::vector<LegendItem> LegendFor(const OpenRun& open)
{
    if (open.showPointers) return { { LegendMark::Link, "points to" }, { LegendMark::Null, "NULL" } };

    bool link = false, back = false, null = false, unset = false, invalid = false;
    for (const SceneBox& box : open.scene.boxes) {
        std::vector<Slot> slots = box.cells;
        if (box.hasBack) slots.push_back(box.back);
        for (Slot slot : slots) {
            link = link || slot == Slot::Link;
            null = null || slot == Slot::Null;
            unset = unset || slot == Slot::Unset;
            invalid = invalid || slot == Slot::Unknown;
        }
        back = back || box.hasBack;
    }

    std::vector<LegendItem> items;
    if (link) items.push_back({ LegendMark::Link, back ? "next" : "pointer" });
    if (back) items.push_back({ LegendMark::Back, "prev" });
    if (null) items.push_back({ LegendMark::Null, "NULL" });
    if (unset) items.push_back({ LegendMark::Unset, "never set" });
    if (invalid) items.push_back({ LegendMark::Invalid, "not a valid address" });
    if (open.scene.leaked) items.push_back({ LegendMark::Leak, "never freed" });
    return items;
}

inline void DrawLegendMark(LegendMark mark, ImVec2 at, float width, float height)
{
    Paper paper{ ImGui::GetWindowDrawList(), at, ImVec2(width, height), View() };
    paper.view.zoom = uiScale;       // paper units, with (0, 0) in the middle of the mark
    const ImVec2 a(-9, -9), b(9, 9);
    switch (mark) {
    case LegendMark::Link:
    case LegendMark::Back: {
        const ImU32 pen = mark == LegendMark::Link ? PEN_BLUE : PEN_GREEN;
        const float side = mark == LegendMark::Link ? 1.0f : -1.0f;
        paper.dl->AddCircleFilled(paper.At(ImVec2(-10 * side, 0)), S(3.5f), pen);
        paper.Line(ImVec2(-10 * side, 0), ImVec2(4 * side, 0), pen, 2);
        paper.ArrowHead(ImVec2(12 * side, 0), ImVec2(0, 0), pen, 2);
        return;
    }
    case LegendMark::Null:    DrawCell(paper, Slot::Null, a, b, PEN_BLUE); break;
    case LegendMark::Unset:   DrawCell(paper, Slot::Unset, a, b, PEN_BLUE); break;
    case LegendMark::Invalid: DrawCell(paper, Slot::Unknown, a, b, PEN_BLUE); break;
    case LegendMark::Leak:    DrawLeakCorner(paper, ImVec2(9, -9), 11.0f); break;
    }
    paper.Outline(a, b, INK, 0, 1);
}

// Returns the height that the legend needs. A narrow window needs two rows.
inline float Legend(const OpenRun& open, ImVec2 min, float width, bool draw)
{
    const float size = S(SIZE_SMALL), row = S(28.0f), markWidth = S(30.0f), left = S(14.0f);
    float x = left, y = S(4.0f);
    for (const LegendItem& item : LegendFor(open)) {
        const float itemWidth = markWidth + S(6.0f) + TextWidth(fonts.text, size, item.text);
        if (x > left && x + itemWidth > width - left) {
            x = left;
            y += row;
        }
        if (draw) {
            DrawLegendMark(item.mark, ImVec2(min.x + x, min.y + y), markWidth, row);
            ImGui::GetWindowDrawList()->AddText(fonts.text, size, ImVec2(min.x + x + markWidth + S(6.0f), min.y + y + (row - size) / 2), INK, item.text);
        }
        x += itemWidth + S(18.0f);
    }
    return y + row + S(4.0f);
}

// ---------------------------------------------------------------- the middle of the window

inline void CanvasPanel(App& app)
{
    const ImVec2 min = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    if (app.showOutput) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, S(24.0f, 20.0f));
        ImGui::BeginChild("output", size, ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PopStyleVar();
        OutputPanel(app);
        ImGui::EndChild();
        return;
    }

    const OpenRun& open = app.open;
    const bool drawing = open.showPointers ? !open.steps.empty() : !open.log.blocks.empty();
    const float bar = drawing || !open.steps.empty() ? S(48.0f) : 0.0f;
    const float legend = drawing ? Legend(open, min, size.x, false) : 0.0f;
    if (bar > 0) {
        ImGui::SetCursorPos(ImVec2(0, 0));
        ImGui::BeginChild("bar", ImVec2(size.x, bar));
        PaperBar(app);
        ImGui::EndChild();
    }

    const ImVec2 paperMin(min.x, min.y + bar), paperSize(size.x, size.y - bar - legend);
    ImGui::SetCursorScreenPos(paperMin);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, PAPER);
    ImGui::BeginChild("paper", paperSize, 0, drawing ? ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoScrollbar : 0);
    ImGui::PopStyleColor();
    const Paper background{ ImGui::GetWindowDrawList(), paperMin, paperSize, drawing ? app.open.CurrentView() : View() };
    background.Squares();
    if (open.program.empty()) WelcomePaper(app, paperMin, paperSize);
    else if (drawing) RunPaper(app, paperMin, paperSize);
    else NothingToDraw(app);
    ImGui::EndChild();

    if (legend > 0) {
        const ImVec2 legendMin(min.x, min.y + size.y - legend);
        ImGui::GetWindowDrawList()->AddLine(legendMin, ImVec2(min.x + size.x, legendMin.y), EDGE);
        Legend(open, legendMin, size.x, true);
    }
}

// ---------------------------------------------------------------- details

enum class Verdict { Neutral, Good, Bad };

inline void Headline(Verdict verdict, const std::string& text)
{
    const ImU32 color = verdict == Verdict::Good ? PEN_GREEN : verdict == Verdict::Bad ? PEN_RED : INK;
    if (verdict != Verdict::Neutral) {
        const float size = S(18.0f);
        const ImVec2 at = ImGui::GetCursorScreenPos(), middle(at.x + size / 2, at.y + S(12.0f));
        if (verdict == Verdict::Good) DrawCheck(ImGui::GetWindowDrawList(), middle, size, color);
        else DrawCross(ImGui::GetWindowDrawList(), middle, size, color);
        ImGui::Dummy(ImVec2(size, 1));
        ImGui::SameLine();
    }
    WrappedIn(fonts.bold, 21.0f, color, text);
}

inline void MemorySummary(const OpenRun& open)
{
    const MemLog& log = open.log;
    size_t bytes = 0;
    for (const MemBlock& b : log.blocks) bytes += b.size;
    const std::string blocks = Count(log.blocks.size(), "block"), size = Count(bytes, "byte");
    const std::string calls = std::to_string(log.allocs) + " allocated, " + std::to_string(log.frees) + " freed.";

    if (log.state == "crashed") {
        Headline(Verdict::Bad, "The program crashed");
        WrappedIn(fonts.text, SIZE_SMALL, PENCIL, "This is its memory at that moment: " + blocks + ", " + size + ". " + calls);
    }
    else if (!open.Ended()) {
        Headline(Verdict::Neutral, blocks + " in use");
        WrappedIn(fonts.text, SIZE_SMALL, PENCIL, calls + " " + size + " in use. The program is still running, or was stopped before its end.");
    }
    else if (log.blocks.empty()) {
        Headline(Verdict::Good, "No leaks");
        WrappedIn(fonts.text, SIZE_SMALL, PENCIL, calls);
    }
    else {
        Headline(Verdict::Bad, blocks + " never freed");
        WrappedIn(fonts.text, SIZE_SMALL, PENCIL, calls + " " + size + " leaked.");
    }
}

inline void SectionTitle(const std::string& text)
{
    ImGui::Dummy(S(0, 1.0f));
    ImGui::Separator();
    ImGui::Dummy(S(0, 1.0f));
    TextIn(fonts.bold, SIZE_TEXT, INK, text);
}

// The names of the facts are in one column and their values in another.
inline void FactName(const std::string& name)
{
    TextIn(fonts.text, SIZE_SMALL, PENCIL, name);
    ImGui::SameLine(ImGui::GetStyle().WindowPadding.x + S(84.0f));
}

inline void Fact(const std::string& name, const std::string& value, ImFont* font, ImU32 color = INK)
{
    FactName(name);
    if (font == fonts.mono) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + S(2.0f)); // its letters sit higher
    WrappedIn(font, font == fonts.mono ? 15.0f : SIZE_SMALL, color, value);
}

// "#3  40"
inline std::string BlockWithValue(const OpenRun& open, int block)
{
    const MemBlock& b = open.log.blocks[block];
    const int s = open.structureOf[block];
    const std::string text = s >= 0 ? ValuePreview(open.log, b, PointerFields(open.analysis.structures[s])) : BlockName(b);
    return BlockId(b) + (text.empty() ? "" : "  " + text);
}

// A pointer field of the selected block. Clicking it goes to the block it points to.
inline void PointerFact(App& app, const std::string& name, size_t offset)
{
    int target = -1;
    const Slot slot = ReadSlot(app.open.log, app.open.log.blocks[app.open.selectedBlock], offset, &target);
    if (slot != Slot::Link) return Fact(name, SlotText(slot), fonts.bold, slot == Slot::Null ? PENCIL : PEN_RED);

    FactName(name);
    ImGui::PushStyleColor(ImGuiCol_TextLink, name == "prev" || name == "parent" ? PEN_GREEN : PEN_BLUE);
    ImGui::PushFont(fonts.bold, SIZE_SMALL);
    ImGui::PushID(static_cast<int>(offset));
    if (ImGui::TextLink(BlockWithValue(app.open, target).c_str())) app.SelectBlock(target);
    ImGui::PopID();
    ImGui::PopFont();
    ImGui::PopStyleColor();
}

// The bytes of a block, eight in a row like a pointer. The bytes of a pointer are
// underlined in the colour of its arrow.
inline void BytesTable(const OpenRun& open, const MemBlock& b, const std::vector<size_t>& pointers, int backSlot)
{
    TextIn(fonts.text, SIZE_SMALL, PENCIL, "bytes in memory");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float cell = S(25.0f), row = S(21.0f), textSize = S(15.0f);
    const size_t shown = std::min<size_t>(b.bytes.size(), 40), pointerSize = open.log.ptrSize;
    for (size_t i = 0; i < shown; ++i) {
        const size_t field = i / pointerSize * pointerSize;
        const bool pointer = std::find(pointers.begin(), pointers.end(), field) != pointers.end();
        const ImU32 pen = !pointer ? INK : static_cast<int>(field) == backSlot ? PEN_GREEN : PEN_BLUE;
        const ImVec2 p(at.x + (i % 8) * cell, at.y + (i / 8) * row);
        char hex[8];
        std::snprintf(hex, sizeof(hex), "%02x", b.bytes[i]);
        dl->AddText(fonts.mono, textSize, p, pen, hex);
        const bool lastByte = i % pointerSize == pointerSize - 1;
        if (pointer) dl->AddLine(ImVec2(p.x, p.y + S(17.0f)), ImVec2(p.x + (lastByte ? S(16.0f) : cell), p.y + S(17.0f)), pen, S(2.0f));
    }
    ImGui::Dummy(ImVec2(8 * cell, ((shown + 7) / 8) * row));
    Tooltip("Underlined bytes are pointers, with the lowest byte first.\ncd means that the program never wrote there.");
    if (shown < b.size) TextIn(fonts.text, SIZE_SMALL, PENCIL, "and " + std::to_string(b.size - shown) + " more");
}

inline void SelectedBlock(App& app)
{
    const OpenRun& open = app.open;
    const int block = open.selectedBlock;
    if (block < 0) {
        if (!open.log.blocks.empty()) WrappedIn(fonts.text, SIZE_SMALL, INK, "Click a node to see its pointers and bytes.");
        return;
    }
    const MemBlock& b = open.log.blocks[block];
    const Structure* s = open.structureOf[block] >= 0 ? &open.analysis.structures[open.structureOf[block]] : nullptr;
    const std::vector<size_t> pointers = s ? PointerFields(*s) : std::vector<size_t>();

    SectionTitle(BlockId(b) + "  " + BlockName(b));
    const std::string value = ValuePreview(open.log, b, pointers);
    if (s && !value.empty()) Fact("value", value, fonts.bold, value == "not set" ? PEN_RED : INK);
    Fact("address", AddrText(b.addr), fonts.mono);
    if (s) {
        for (size_t offset : pointers) PointerFact(app, FieldName(*s, offset), offset);
    }
    else {
        for (size_t o = 0; o + open.log.ptrSize <= b.bytes.size() && o < 64; o += open.log.ptrSize)
            if (LinkAt(open.log, block, o) >= 0) PointerFact(app, "points to", o);
    }
    Fact("size", Count(b.size, "byte"), fonts.text);
    Fact("malloc in", SourceText(b.file, b.line), fonts.text);
    BytesTable(open, b, pointers, s ? s->backSlot : -1);
}

// A list row with a text on the left and a quiet one on the right.
inline bool ListRow(int id, const std::string& left, const std::string& right, bool chosen)
{
    const float height = S(26.0f), size = S(SIZE_SMALL), width = ImGui::GetContentRegionAvail().x;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    const bool clicked = ImGui::Selectable("##row", chosen, 0, ImVec2(0, height));
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float y = at.y + (height - size) / 2, rightWidth = TextWidth(fonts.text, size, right);
    dl->AddText(fonts.text, size, ImVec2(at.x + width - rightWidth - S(6.0f), y), PENCIL, right.c_str());
    dl->AddText(fonts.bold, size, ImVec2(at.x + S(6.0f), y), INK, FitText(fonts.bold, size, width - rightWidth - S(24.0f), left).c_str());
    return clicked;
}

// Takes the rest of the panel. In a low window the panel scrolls instead of squeezing it.
inline void BeginList(const char* id)
{
    const float height = std::max(S(140.0f), ImGui::GetContentRegionAvail().y);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::BeginChild(id, ImVec2(0, height));
}

inline void EndList()
{
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

inline void BlockList(App& app)
{
    const OpenRun& open = app.open;
    if (open.log.blocks.empty()) return;
    int clicked = -1;
    SectionTitle("All blocks");
    BeginList("blocks");
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(open.log.blocks.size()));
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            if (ListRow(i, BlockWithValue(open, i), "line " + std::to_string(open.log.blocks[i].line), i == open.selectedBlock)) clicked = i;
    EndList();
    if (clicked >= 0) app.SelectBlock(clicked);
}

inline void SelectedStep(const OpenRun& open)
{
    if (open.selectedStep < 0) {
        WrappedIn(fonts.text, SIZE_SMALL, INK, "Click a step to see its details.");
        return;
    }
    const PtrSnapshot& s = open.steps[open.selectedStep];
    SectionTitle("Step " + std::to_string(open.selectedStep + 1) + ": " + s.name);
    Fact("it is at", s.varAddr, fonts.mono);
    Fact("it holds", s.isNull ? "NULL" : s.targetAddr, fonts.mono, s.isNull ? PENCIL : PEN_BLUE);
    if (s.isNull) Fact("*" + s.name, "would crash here", fonts.bold, PEN_RED);
    else Fact("*" + s.name, s.value + "  (" + Count(s.size, "byte") + ")", fonts.bold);
    Fact("saved in", SourceText(s.file, s.line), fonts.text);
}

inline void StepList(OpenRun& open)
{
    SectionTitle("All steps");
    BeginList("steps");
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(open.steps.size()));
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const PtrSnapshot& s = open.steps[i];
            const std::string text = std::to_string(i + 1) + "  " + s.name + (s.isNull ? " is NULL" : " points to " + s.value);
            if (!ListRow(i, text, "line " + std::to_string(s.line), i == open.selectedStep)) continue;
            open.selectedStep = i;
            const ImVec2 at = PointerPage(open.steps.size()).At(i);
            open.pointerView.LookAt(ImVec2(at.x + 240.0f, at.y + 30.0f));
        }
    EndList();
}

inline void DetailsPanel(App& app)
{
    if (app.open.showPointers) {
        Headline(Verdict::Neutral, Count(app.open.steps.size(), "step"));
        WrappedIn(fonts.text, SIZE_SMALL, PENCIL, "The box on the left is the pointer. The address in it is where the arrow goes.");
        SelectedStep(app.open);
        StepList(app.open);
        return;
    }
    MemorySummary(app.open);
    SelectedBlock(app);
    BlockList(app);
}

// ---------------------------------------------------------------- the whole window

inline void BeginPanel(const char* id, ImVec2 pos, ImVec2 size, ImU32 color, ImVec2 padding)
{
    ImGui::SetCursorPos(pos);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    ImGui::BeginChild(id, size, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

inline void DrawWindow(App& app)
{
    const ImVec2 size = ImGui::GetIO().DisplaySize, none(0, 0);
    ImGui::SetNextWindowPos(none);
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, none);
    ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();

    // what is open can change while the panels are drawn, so decide this only once
    const bool details = app.open.Has() && !app.showOutput;
    const float bar = S(56.0f), height = size.y - bar, left = std::min(S(232.0f), size.x * 0.24f);
    const float right = details ? std::min(S(300.0f), size.x * 0.30f) : 0.0f;

    BeginPanel("top", none, ImVec2(size.x, bar), COVER, none);
    TopBar(app);
    ImGui::EndChild();

    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, COVER_LIGHT);
    BeginPanel("runs", ImVec2(0, bar), ImVec2(left, height), COVER, S(10.0f, 6.0f));
    RunsPanel(app);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    BeginPanel("canvas", ImVec2(left, bar), ImVec2(size.x - left - right, height), WHITE, none);
    CanvasPanel(app);
    ImGui::EndChild();

    if (details) {
        BeginPanel("details", ImVec2(size.x - right, bar), ImVec2(right, height), WHITE, S(16.0f, 14.0f));
        const ImVec2 corner = ImGui::GetWindowPos();
        ImGui::GetWindowDrawList()->AddLine(corner, ImVec2(corner.x, corner.y + height), EDGE);
        DetailsPanel(app);
        ImGui::EndChild();
    }
    ImGui::End();
}
