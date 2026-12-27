#pragma once
// 1st year: the steps saved by TRACK_PTR(p). Reads the log and draws every step as
// two boxes, the pointer variable and the value it points to.

#include "memviz_draw.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

struct PtrSnapshot {
    std::string name, varAddr, targetAddr, value;
    size_t size = 0;
    std::string file;
    int line = 0;
    bool isNull = false;
    std::string change;              // compared with the previous step of the same pointer
};

// "000000000061FE14" -> "0x61FE14", like the addresses of the nodes
inline std::string ShortAddr(const std::string& hex)
{
    const size_t first = hex.find_first_not_of('0', hex.rfind("0x", 0) == 0 ? 2 : 0);
    return first == std::string::npos ? hex : "0x" + hex.substr(first);
}

inline std::string DescribeChange(const PtrSnapshot& now, const PtrSnapshot& before)
{
    if (now.targetAddr != before.targetAddr) {
        if (now.isNull) return now.name + " no longer points to anything";
        return now.name + (before.isNull ? " now points to a value" : " now points to another address");
    }
    if (now.value != before.value) return "the value changed from " + before.value + " to " + now.value;
    return "";
}

// PTR,name,address of the pointer,address it holds or NULL,value,size,file,line
inline bool ParsePtrRow(const std::string& row, PtrSnapshot& s)
{
    std::stringstream ss(row);
    std::string tag, size;
    std::getline(ss, tag, ',');
    if (tag != "PTR") return false;
    std::getline(ss, s.name, ',');
    std::getline(ss, s.varAddr, ',');
    std::getline(ss, s.targetAddr, ',');
    std::getline(ss, s.value, ',');
    std::getline(ss, size, ',');
    std::getline(ss, s.file);                    // "file,line", and the file may contain commas
    const size_t comma = s.file.rfind(',');
    if (comma == std::string::npos) return false; // the row is still being written
    try {
        s.size = std::stoull(size);
        s.line = std::stoi(s.file.substr(comma + 1));
    }
    catch (...) { return false; }
    s.file.erase(comma);

    s.isNull = s.targetAddr == "NULL";
    s.varAddr = ShortAddr(s.varAddr);
    if (!s.isNull) s.targetAddr = ShortAddr(s.targetAddr);
    return true;
}

inline bool ParsePtrLogFile(const std::filesystem::path& path, std::vector<PtrSnapshot>& out)
{
    std::ifstream file(path);
    if (!file.is_open()) return false;

    std::vector<PtrSnapshot> steps;
    std::string row;
    while (std::getline(file, row)) {
        if (!row.empty() && row.back() == '\r') row.pop_back();
        PtrSnapshot s;
        if (!ParsePtrRow(row, s)) continue;
        for (size_t i = steps.size(); i-- > 0;) {
            if (steps[i].name != s.name || steps[i].varAddr != s.varAddr) continue;
            s.change = DescribeChange(s, steps[i]);
            break;
        }
        steps.push_back(std::move(s));
    }
    out = std::move(steps);
    return true;
}

// Steps go down the page, and many steps continue in the next column.
struct PointerPage {
    static constexpr float STEP_W = 560.0f, STEP_H = 138.0f;  // one step, with the space around it
    static constexpr float VAR_X = 48.0f, VALUE_X = 328.0f, BOX_WIDTH = 156.0f, BOX_HEIGHT = 60.0f;
    size_t count = 0, perColumn = 1;

    explicit PointerPage(size_t steps) : count(std::min(steps, MAX_DRAWN))
    {
        const size_t columns = std::max<size_t>(1, static_cast<size_t>(std::lround(std::sqrt(count * 0.25))));
        perColumn = std::max<size_t>(1, (count + columns - 1) / columns);
    }
    ImVec2 At(size_t i) const { return ImVec2((i / perColumn) * STEP_W, (i % perColumn) * STEP_H + 30.0f); }
    ImVec2 Size() const
    {
        const size_t columns = (count + perColumn - 1) / perColumn;
        return ImVec2(columns * STEP_W - (STEP_W - VALUE_X - BOX_WIDTH), std::min(count, perColumn) * STEP_H - 14.0f);
    }
};

inline void DrawPointerStep(const Paper& paper, const PtrSnapshot& s, size_t index, ImVec2 at, bool selected, bool hovered)
{
    const float w = PointerPage::BOX_WIDTH, h = PointerPage::BOX_HEIGHT, middle = at.y + h / 2;
    const ImVec2 var(at.x + PointerPage::VAR_X, at.y), varEnd(var.x + w, at.y + h);
    const ImVec2 value(at.x + PointerPage::VALUE_X, at.y), valueEnd(value.x + w, at.y + h);
    const ImVec2 dot(varEnd.x - 16, at.y + 19);
    const std::vector<ImVec2> arrow = { dot, ImVec2(dot.x + 70, dot.y), ImVec2(value.x - 60, middle), ImVec2(value.x, middle) };
    const ImU32 edge = selected || hovered ? PEN_BLUE : INK;

    if (selected) {
        paper.Fill(ImVec2(var.x - 7, var.y - 7), ImVec2(varEnd.x + 7, varEnd.y + 7), MARKER, 12);
        if (!s.isNull) {
            paper.Fill(ImVec2(value.x - 7, value.y - 7), ImVec2(valueEnd.x + 7, valueEnd.y + 7), MARKER, 12);
            paper.Curve(arrow, MARKER, 9);
        }
    }
    paper.Text(fonts.bold, 30, ImVec2(at.x, at.y + 12), selected ? PEN_BLUE : PENCIL, std::to_string(index + 1));

    // the pointer variable: its name, the address it holds and where it is itself
    paper.Fill(var, varEnd, LABEL_PAPER, 6);
    paper.TextInWidth(fonts.bold, 22, ImVec2(var.x + 11, var.y + 5), w - 44, INK, s.name);
    paper.TextInWidth(fonts.mono, 15, ImVec2(var.x + 11, var.y + 35), w - 16, s.isNull ? PENCIL : PEN_BLUE, s.isNull ? "NULL" : s.targetAddr);
    paper.Outline(var, varEnd, edge, 6, 1.5f);
    paper.TextInWidth(fonts.mono, 13, ImVec2(var.x, varEnd.y + 9), w + 20, PENCIL, "at " + s.varAddr);

    if (s.isNull) {
        DrawCell(paper, Slot::Null, ImVec2(dot.x - 10, dot.y - 10), ImVec2(dot.x + 10, dot.y + 10), PEN_BLUE);
    }
    else {
        paper.Fill(value, valueEnd, WHITE, 6);
        paper.TextInWidth(fonts.bold, 28, ImVec2(value.x + 14, value.y + 14), w - 20, INK, s.value);
        paper.Outline(value, valueEnd, edge, 6, 1.5f);
        paper.TextInWidth(fonts.mono, 13, ImVec2(value.x, valueEnd.y + 9), w + 20, PENCIL, "at " + s.targetAddr);

        paper.dl->AddCircleFilled(paper.At(dot), std::max(1.5f, paper.Px(4.5f)), PEN_BLUE);
        paper.Curve(arrow, PEN_BLUE, 2.4f);
        paper.ArrowHead(arrow[3], arrow[2], PEN_BLUE, 2.4f);
    }
    if (!s.change.empty()) paper.Text(fonts.pen, 19, ImVec2(var.x, var.y - 30), PEN_GREEN, s.change);
}

// Returns the step under the mouse, or -1.
inline int DrawPointers(const Paper& paper, const std::vector<PtrSnapshot>& steps, int selected, bool mouseOnPaper)
{
    const PointerPage page(steps.size());
    int hovered = -1;
    for (size_t i = 0; i < page.count; ++i) {
        const ImVec2 at = page.At(i), a(at.x, at.y - 30), b(at.x + PointerPage::VALUE_X + PointerPage::BOX_WIDTH, at.y + 84);
        if (!paper.Visible(a, b)) continue;
        const bool under = mouseOnPaper && ImGui::IsMouseHoveringRect(paper.At(a), paper.At(b));
        if (under) hovered = static_cast<int>(i);
        DrawPointerStep(paper, steps[i], i, at, selected == static_cast<int>(i), under);
    }
    return hovered;
}
