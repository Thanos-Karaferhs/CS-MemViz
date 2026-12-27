#pragma once
// The drawing area: squared paper that can be moved and zoomed, and the boxes and
// arrows of a Scene on it.

#include "imgui.h"
#include "memviz_layout.h"
#include "memviz_theme.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

const float MIN_ZOOM = 0.05f, MAX_ZOOM = 3.0f;
const float SIMPLE_ZOOM = 0.66f;     // below this an address cannot be read, so nodes show only their value, but bigger

// Which part of the paper is visible. It glides to 'goal' when something else moves it.
struct View {
    ImVec2 center;                   // the paper position in the middle of the canvas
    float zoom = 1.0f;               // screen pixels per paper unit
    ImVec2 goalCenter;
    float goalZoom = 1.0f;
    ImVec2 canvas;                   // size on the screen in the last frame
    bool touched = false;            // moved by the student: do not fit it automatically any more

    bool Moving() const { return goalZoom != zoom || goalCenter.x != center.x || goalCenter.y != center.y; }

    // Shows everything. Small drawings are not blown up.
    void Fit(ImVec2 content, ImVec2 area, bool jump)
    {
        const float border = S(36.0f), bottom = S(64.0f); // the zoom buttons are at the bottom
        const float room = std::min((area.x - 2 * border) / std::max(content.x, 1.0f),
                                    (area.y - border - bottom) / std::max(content.y, 1.0f));
        goalZoom = std::clamp(room, MIN_ZOOM, 1.2f * uiScale);
        goalCenter.x = content.x / 2;
        goalCenter.y = content.y / 2 + (bottom - border) / 2 / goalZoom;
        // a small drawing sits a bit above the middle, where the eye expects it
        const float spare = area.y - content.y * goalZoom;
        if (spare > S(200.0f)) goalCenter.y += spare * 0.12f / goalZoom;
        touched = false;
        if (jump) Jump();
    }

    void Jump() { center = goalCenter; zoom = goalZoom; }

    void Pan(ImVec2 pixels)
    {
        center.x -= pixels.x / zoom;
        center.y -= pixels.y / zoom;
        Stop();
    }

    // 'point' (pixels from the middle of the canvas) stays where it is.
    void ZoomAt(ImVec2 point, float factor)
    {
        const float before = zoom;
        zoom = std::clamp(zoom * factor, MIN_ZOOM, MAX_ZOOM * uiScale);
        center.x += point.x / before - point.x / zoom;
        center.y += point.y / before - point.y / zoom;
        Stop();
    }

    // Moves only if the student cannot see that place now.
    void LookAt(ImVec2 paperPos)
    {
        const bool inside = std::fabs(paperPos.x - center.x) * zoom < canvas.x * 0.45f &&
                            std::fabs(paperPos.y - center.y) * zoom < canvas.y * 0.45f;
        const bool readable = zoom > 0.3f * uiScale;
        if (inside && readable) return;
        goalCenter = paperPos;
        goalZoom = readable ? zoom : 0.75f * uiScale;
        touched = true;
    }

    void Update(float seconds)
    {
        if (!Moving()) return;
        const float step = 1.0f - std::exp(-std::min(seconds, 0.05f) * 14.0f);
        center.x += (goalCenter.x - center.x) * step;
        center.y += (goalCenter.y - center.y) * step;
        zoom += (goalZoom - zoom) * step;
        const float left = std::fabs(goalCenter.x - center.x) + std::fabs(goalCenter.y - center.y);
        if (left * zoom < 0.5f && std::fabs(goalZoom - zoom) < 0.002f) Jump();
    }

private:
    void Stop()
    {
        goalCenter = center;
        goalZoom = zoom;
        touched = true;
    }
};

// Draws in paper units on a part of the screen.
struct Paper {
    ImDrawList* dl;
    ImVec2 min, size;                // the canvas on the screen
    View view;

    float Px(float units) const { return units * view.zoom; }
    // Zoom without the DPI of the screen, to decide how much detail fits
    float Zoom() const { return view.zoom / uiScale; }

    ImVec2 At(ImVec2 p) const
    {
        return ImVec2(min.x + size.x / 2 + (p.x - view.center.x) * view.zoom,
                      min.y + size.y / 2 + (p.y - view.center.y) * view.zoom);
    }

    bool Visible(ImVec2 a, ImVec2 b) const
    {
        const ImVec2 p = At(a), q = At(b);
        return q.x >= min.x && q.y >= min.y && p.x <= min.x + size.x && p.y <= min.y + size.y;
    }

    void Squares() const
    {
        float step = 24.0f * view.zoom;
        while (step < S(14.0f)) step *= 2;
        const ImVec2 zero = At(ImVec2(0, 0));
        for (float x = min.x + std::fmod(std::fmod(zero.x - min.x, step) + step, step); x < min.x + size.x; x += step)
            dl->AddLine(ImVec2(std::floor(x), min.y), ImVec2(std::floor(x), min.y + size.y), PAPER_LINE);
        for (float y = min.y + std::fmod(std::fmod(zero.y - min.y, step) + step, step); y < min.y + size.y; y += step)
            dl->AddLine(ImVec2(min.x, std::floor(y)), ImVec2(min.x + size.x, std::floor(y)), PAPER_LINE);
    }

    void Fill(ImVec2 a, ImVec2 b, ImU32 color, float round = 0) const
    {
        dl->AddRectFilled(At(a), At(b), color, Px(round));
    }

    void Outline(ImVec2 a, ImVec2 b, ImU32 color, float round, float thickness) const
    {
        dl->AddRect(At(a), At(b), color, Px(round), std::max(1.0f, Px(thickness)));
    }

    void Line(ImVec2 a, ImVec2 b, ImU32 color, float thickness) const
    {
        dl->AddLine(At(a), At(b), color, std::max(1.0f, Px(thickness)));
    }

    // Whole font sizes only: every size needs its own letters in the font texture.
    float FontPx(float units) const { return std::max(1.0f, std::round(Px(units))); }

    // Text smaller than 5 pixels cannot be read, so it is left out.
    void Text(ImFont* font, float units, ImVec2 pos, ImU32 color, const std::string& text) const
    {
        if (Px(units) >= 5.0f) dl->AddText(font, FontPx(units), At(pos), color, text.c_str());
    }

    void TextInWidth(ImFont* font, float units, ImVec2 pos, float width, ImU32 color, const std::string& text) const
    {
        if (Px(units) >= 5.0f) Text(font, units, pos, color, FitText(font, FontPx(units), Px(width), text));
    }

    void TextCentered(ImFont* font, float units, ImVec2 a, ImVec2 b, ImU32 color, const std::string& text) const
    {
        const float px = FontPx(units);
        const ImVec2 p = At(a), q = At(b), t = font->CalcTextSizeA(px, FLT_MAX, 0.0f, text.c_str());
        dl->AddText(font, px, ImVec2((p.x + q.x - t.x) / 2, (p.y + q.y - t.y) / 2), color, text.c_str());
    }

    void ArrowHead(ImVec2 tip, ImVec2 from, ImU32 color, float thickness) const
    {
        float dx = tip.x - from.x, dy = tip.y - from.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length < 0.01f) return;
        dx /= length;
        dy /= length;
        const float l = std::max(4.0f, Px(6.0f + thickness * 2.0f)), w = l * 0.55f;
        const ImVec2 t = At(tip), base(t.x - dx * l, t.y - dy * l);
        dl->AddTriangleFilled(t, ImVec2(base.x - dy * w, base.y + dx * w), ImVec2(base.x + dy * w, base.y - dx * w), color);
    }

    // points = start, two control points, end
    void Curve(const std::vector<ImVec2>& p, ImU32 color, float thickness) const
    {
        dl->AddBezierCubic(At(p[0]), At(p[1]), At(p[2]), At(p[3]), color, std::max(1.0f, Px(thickness)));
    }

    // Straight lines with round corners.
    void Route(const std::vector<ImVec2>& p, ImU32 color, float thickness) const
    {
        dl->PathLineTo(At(p[0]));
        for (size_t i = 1; i + 1 < p.size(); ++i) {
            const ImVec2 corner = p[i];
            const auto stepTowards = [&](ImVec2 other) {
                const float dx = other.x - corner.x, dy = other.y - corner.y;
                const float length = std::max(0.01f, std::sqrt(dx * dx + dy * dy));
                const float r = std::min(10.0f, length / 2) / length;
                return ImVec2(corner.x + dx * r, corner.y + dy * r);
            };
            dl->PathLineTo(At(stepTowards(p[i - 1])));
            dl->PathBezierQuadraticCurveTo(At(corner), At(stepTowards(p[i + 1])));
        }
        dl->PathLineTo(At(p.back()));
        dl->PathStroke(color, std::max(1.0f, Px(thickness)));
    }
};

// ---------------------------------------------------------------- symbols

// A pointer cell: a dot for a real pointer, a slash for NULL, "?" if it was never set
// and "!" if it holds something that is not the address of an allocated block.
inline void DrawCell(const Paper& paper, Slot slot, ImVec2 a, ImVec2 b, ImU32 pen)
{
    const ImVec2 mid((a.x + b.x) / 2, (a.y + b.y) / 2);
    if (slot == Slot::Link) {
        paper.dl->AddCircleFilled(paper.At(mid), std::max(1.5f, paper.Px(4.0f)), pen);
    }
    else if (slot == Slot::Null) {
        paper.Line(ImVec2(mid.x - 6, mid.y + 7), ImVec2(mid.x + 6, mid.y - 7), PENCIL, 1.6f);
    }
    else {
        paper.Fill(ImVec2(a.x + 1, a.y + 1), ImVec2(b.x - 1, b.y - 1), RED_PAPER);
        paper.TextCentered(fonts.bold, 21.0f, a, b, PEN_RED, slot == Slot::Unset ? "?" : "!");
    }
}

// The child of a tree node that is NULL, was never set or is not valid: a short line to a
// small square. 'node' is the middle of the circle.
inline void DrawMissingChild(const Paper& paper, Slot slot, ImVec2 node, size_t k, size_t count)
{
    const ImVec2 from = MissingChildAt(k, count, TREE_D / 2), to = MissingChildAt(k, count, TREE_D / 2 + 20.0f);
    const ImVec2 a(node.x + to.x - 9, node.y + to.y - 9), b(a.x + 18, a.y + 18);
    const ImU32 color = slot == Slot::Null ? PENCIL : PEN_RED;
    paper.Line(ImVec2(node.x + from.x, node.y + from.y), ImVec2(node.x + to.x, node.y + to.y), color, 1.5f);
    paper.Fill(a, b, WHITE);
    DrawCell(paper, slot, a, b, PEN_BLUE);
    paper.Outline(a, b, color, 0, 1.2f);
}

// The red folded corner of a block that was never freed.
inline void DrawLeakCorner(const Paper& paper, ImVec2 topRight, float size = 15.0f)
{
    paper.dl->AddTriangleFilled(paper.At(ImVec2(topRight.x - size, topRight.y)), paper.At(topRight),
                                paper.At(ImVec2(topRight.x, topRight.y + size)), PEN_RED);
}

// The same on a round node.
inline void DrawLeakEdge(const Paper& paper, ImVec2 center, float radius)
{
    const float corner = -0.785f, half = 0.46f; // the top right, in radians
    paper.dl->PathArcTo(paper.At(center), paper.Px(radius), corner - half, corner + half);
    paper.dl->PathFillConvex(PEN_RED);
}

inline ImU32 PenOf(ArrowKind kind)
{
    switch (kind) {
    case ArrowKind::Link:  return PEN_BLUE;
    case ArrowKind::Back:  return PEN_GREEN;
    case ArrowKind::Owner: return INK;
    case ArrowKind::Bad:   return PEN_RED;
    }
    return INK;
}

// ---------------------------------------------------------------- the scene

class SceneDrawer {
public:
    // 'selectedBlock' is an index in MemLog::blocks, or -1.
    SceneDrawer(const Paper& where, const Scene& what, const MemLog& memLog, int selectedBlock)
        : paper(where), scene(what), log(memLog), selected(selectedBlock) {}

    // Returns the block under the mouse, or -1.
    int Draw(bool mouseOnPaper) const
    {
        // the highlighter goes first, under the ink
        for (const SceneBox& box : scene.boxes)
            if (box.block == selected) DrawMarker(box);
        for (const SceneArrow& arrow : scene.arrows)
            if (Touches(arrow) && InView(arrow)) DrawLine(arrow, MARKER, 9.0f);

        int hovered = -1;
        for (const SceneBox& box : scene.boxes) {
            const ImVec2 end(box.pos.x + box.size.x, box.pos.y + box.size.y);
            if (!paper.Visible(box.pos, end)) continue;
            const bool under = mouseOnPaper && ImGui::IsMouseHoveringRect(paper.At(box.pos), paper.At(end)) && (!IsRound(box) || InCircle(box));
            if (under) hovered = box.block;
            if (IsRound(box)) DrawTreeNode(box, under);
            else DrawBox(box, end, under);
        }

        // after the boxes: an arrow starts at the dot inside a pointer cell
        for (const SceneArrow& arrow : scene.arrows)
            if ((!arrow.onlySelected || Touches(arrow)) && InView(arrow)) DrawArrow(arrow);
        for (const SceneNote& note : scene.notes) DrawNote(note);
        return hovered;
    }

private:
    const Paper& paper;
    const Scene& scene;
    const MemLog& log;
    int selected;

    bool Touches(const SceneArrow& a) const { return selected >= 0 && (a.from == selected || a.to == selected); }

    bool InView(const SceneArrow& a) const
    {
        return paper.Visible(ImVec2(a.min.x - 10, a.min.y - 10), ImVec2(a.max.x + 10, a.max.y + 10));
    }

    void DrawMarker(const SceneBox& box) const
    {
        const float grow = std::max(7.0f, 4.0f / paper.view.zoom);
        if (IsRound(box)) {
            paper.dl->AddCircleFilled(paper.At(Center(box)), paper.Px(TREE_D / 2 + grow), MARKER);
            return;
        }
        paper.Fill(ImVec2(box.pos.x - grow, box.pos.y - grow),
                   ImVec2(box.pos.x + box.size.x + grow, box.pos.y + box.size.y + grow), MARKER, 6.0f + grow);
    }

    void DrawLine(const SceneArrow& arrow, ImU32 color, float thickness) const
    {
        if (arrow.curve) paper.Curve(arrow.points, color, thickness);
        else paper.Route(arrow.points, color, thickness);
    }

    void DrawArrow(const SceneArrow& arrow) const
    {
        const ImU32 pen = PenOf(arrow.kind);
        const float thickness = 2.2f;
        DrawLine(arrow, pen, thickness);
        paper.ArrowHead(arrow.points.back(), arrow.points[arrow.points.size() - 2], pen, thickness);
    }

    static bool IsRound(const SceneBox& box) { return box.role == BoxRole::TreeNode; }

    static ImVec2 Center(const SceneBox& box) { return ImVec2(box.pos.x + box.size.x / 2, box.pos.y + box.size.y / 2); }

    bool InCircle(const SceneBox& box) const
    {
        const ImVec2 middle = paper.At(Center(box)), mouse = ImGui::GetMousePos();
        return std::hypot(mouse.x - middle.x, mouse.y - middle.y) <= paper.Px(TREE_D / 2);
    }

    static bool IsNode(const SceneBox& box) { return box.role == BoxRole::ListNode || box.role == BoxRole::TreeNode; }

    static ImU32 TitleColor(const SceneBox& box) { return box.valueMissing ? PEN_RED : INK; }

    // Trees are drawn with circles, like on the whiteboard.
    void DrawTreeNode(const SceneBox& box, bool hovered) const
    {
        const ImVec2 c = Center(box);
        const float r = TREE_D / 2;
        for (size_t k = 0; k < box.cells.size(); ++k) {
            const bool tiny = box.cells[k] == Slot::Null && paper.Zoom() < 0.35f; // only the mistakes are worth a mark then
            if (box.cells[k] != Slot::Link && !tiny) DrawMissingChild(paper, box.cells[k], c, k, box.cells.size());
        }

        paper.dl->AddCircleFilled(paper.At(c), paper.Px(r), WHITE);
        if (scene.leaked) DrawLeakEdge(paper, c, r);

        const ImVec2 a(c.x - r, c.y - r), b(c.x + r, c.y + r);
        if (paper.view.zoom < SIMPLE_ZOOM) {
            DrawValue(box, a, b, 46.0f, TREE_D - 18);
        }
        else {
            paper.TextCentered(fonts.text, 13, a, ImVec2(b.x, a.y + 34), PENCIL, BlockId(log.blocks[box.block]));
            DrawValue(box, ImVec2(a.x, c.y - 21), ImVec2(b.x, c.y + 7), 25.0f, TREE_D - 14);
            paper.TextCentered(fonts.mono, 10.5f, ImVec2(a.x, c.y + 9), ImVec2(b.x, c.y + 25), PENCIL, box.address);
        }
        paper.dl->AddCircle(paper.At(c), paper.Px(r), hovered || box.block == selected ? PEN_BLUE : INK, 0,
                            std::max(1.0f, paper.Px(hovered ? 2.6f : 1.8f)));
    }

    void DrawBox(const SceneBox& box, ImVec2 end, bool hovered) const
    {
        paper.Fill(box.pos, end, IsNode(box) ? WHITE : LABEL_PAPER, 6.0f);
        DrawCells(box, end);

        // the part with the value and the address
        const ImVec2 a(box.pos.x + (box.hasBack ? CELL : 0.0f), box.pos.y);
        const ImVec2 b(a.x + BOX_W, end.y);
        if (paper.view.zoom < SIMPLE_ZOOM) DrawValue(box, a, b, 46.0f, BOX_W - 14); // only the value, as large as it fits
        else DrawContents(box, a);

        if (scene.leaked) DrawLeakCorner(paper, ImVec2(b.x, a.y));
        paper.Outline(box.pos, end, hovered || box.block == selected ? PEN_BLUE : INK, 6.0f, hovered ? 2.4f : 1.5f);
    }

    void DrawContents(const SceneBox& box, ImVec2 a) const
    {
        const std::string id = BlockId(log.blocks[box.block]);
        const float idWidth = TextWidth(fonts.text, paper.FontPx(13), id) / paper.view.zoom;
        const float idX = a.x + BOX_W - (scene.leaked ? 17.0f : 7.0f) - idWidth;
        paper.Text(fonts.text, 13, ImVec2(idX, a.y + 4), PENCIL, id);

        const bool value = IsNode(box) && !box.valueMissing;
        paper.TextInWidth(fonts.bold, value ? 23.0f : 18.0f, ImVec2(a.x + 10, a.y + (value ? 5.0f : 8.0f)),
                          idX - a.x - 14, TitleColor(box), box.title);
        paper.TextInWidth(fonts.mono, 14.5f, ImVec2(a.x + 10, a.y + 32), BOX_W - 14, PENCIL, box.address);
    }

    // The value in the middle of a and b, smaller if it is wider than 'room'.
    void DrawValue(const SceneBox& box, ImVec2 a, ImVec2 b, float size, float room) const
    {
        if (box.title.empty()) return;
        size = std::min(size, b.y - a.y);
        const float width = TextWidth(fonts.bold, paper.FontPx(size), box.title) / paper.view.zoom;
        size *= std::min(1.0f, room / std::max(width, 1.0f));
        if (paper.Px(size) >= 4.0f) paper.TextCentered(fonts.bold, size, a, b, TitleColor(box), box.title);
    }

    void DrawCells(const SceneBox& box, ImVec2 end) const
    {
        if (box.role == BoxRole::ListNode) {
            const ImVec2 a(end.x - CELL, box.pos.y);
            const bool shared = box.hasBack && box.cells[0] == Slot::Link; // the dot is where the arrow starts
            DrawCell(paper, box.cells[0], a, shared ? ImVec2(end.x, a.y + 2 * NEXT_Y) : end, PEN_BLUE);
            paper.Line(a, ImVec2(a.x, end.y), INK, 1.0f);
        }
        if (box.hasBack) {
            const ImVec2 b(box.pos.x + CELL, end.y);
            const float middle = box.back == Slot::Link ? PREV_Y : LIST_H / 2;
            DrawCell(paper, box.back, ImVec2(box.pos.x, 2 * (box.pos.y + middle) - end.y), b, PEN_GREEN);
            paper.Line(ImVec2(b.x, box.pos.y), b, INK, 1.0f);
        }
    }

    void DrawNote(const SceneNote& note) const
    {
        const float least = S(14.0f) / paper.view.zoom; // these stay readable when the drawing is small
        switch (note.kind) {
        case NoteKind::Title: {
            const float size = std::max(24.0f, least); // it grows upwards, not over the nodes
            paper.Text(fonts.bold, size, ImVec2(note.pos.x, note.pos.y + 24.0f - size), INK, note.text);
            break;
        }
        case NoteKind::Subtitle: if (paper.Zoom() > 0.5f) paper.Text(fonts.text, 17, note.pos, PENCIL, note.text); break;
        case NoteKind::Pencil:   paper.Text(fonts.bold, std::max(18.0f, least * 0.8f), note.pos, PENCIL, note.text); break;
        case NoteKind::RedPen:   if (paper.Zoom() > 0.3f) paper.Text(fonts.pen, std::max(19.0f, least), note.pos, PEN_RED, note.text); break;
        }
    }
};
