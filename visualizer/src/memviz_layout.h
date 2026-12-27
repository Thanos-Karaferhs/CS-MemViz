#pragma once
// Decides where every node, arrow and note goes on the paper. The result is a Scene
// that is made once per log and drawn every frame by memviz_draw.h.
// Positions are in "paper units": pixels at 100 % zoom.

#include "imgui.h"
#include "memviz_graph.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

const float BOX_W = 128.0f;          // the part of a node with its value and address
const float LIST_H = 56.0f;
const float TREE_D = 96.0f;          // tree nodes are circles, this is the diameter
const float CELL = 26.0f;            // a pointer cell
const float NEXT_Y = 18.0f;          // in a node with prev: next is above and prev below the middle
const float PREV_Y = LIST_H - 16.0f;
const float GAP = 58.0f;             // between the nodes of a list
const float ROW_GAP = 84.0f;         // between the rows of a long list
const float TITLE_H = 82.0f;         // room for the title of a list or tree
const size_t MAX_DRAWN = 1000;       // nodes drawn per structure

enum class BoxRole { ListNode, TreeNode, Owner, Other };
enum class ArrowKind { Link, Back, Owner, Bad };
enum class NoteKind { Title, Subtitle, Pencil, RedPen };

struct SceneBox {
    int block = -1;                  // index in MemLog::blocks
    BoxRole role = BoxRole::Other;
    ImVec2 pos, size;
    std::string title;               // the value, or the type name of an owner / other block
    std::string address;
    bool valueMissing = false;       // "not set"
    std::vector<Slot> cells;         // next, or left and right
    bool hasBack = false;            // prev cell on the left side
    Slot back = Slot::Null;
};

struct SceneArrow {
    int from = -1, to = -1;          // blocks, -1 for an arrow that leads to a text
    ArrowKind kind = ArrowKind::Link;
    bool curve = false;              // points: start, two control points, end. Otherwise a route
    std::vector<ImVec2> points;
    ImVec2 min, max;                 // bounds, to skip what is outside the window
    bool onlySelected = false;       // drawn when one of its nodes is selected
};

struct SceneNote {
    ImVec2 pos;
    NoteKind kind = NoteKind::Pencil;
    std::string text;
};

struct Scene {
    std::vector<SceneBox> boxes;
    std::vector<SceneArrow> arrows;
    std::vector<SceneNote> notes;
    ImVec2 size;
    bool leaked = false;             // the program ended normally and these blocks are still there
};

inline std::string AddrText(uint64_t addr)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%llX", static_cast<unsigned long long>(addr));
    return buf;
}

inline std::string BlockName(const MemBlock& b)
{
    return b.type.empty() ? "malloc(" + b.expr + ")" : b.type;
}

inline std::string BlockId(const MemBlock& b) { return "#" + std::to_string(b.id); }

inline const char* KindName(const Structure& s)
{
    switch (s.kind) {
    case Kind::List:       return s.circular ? "Circular linked list" : "Linked list";
    case Kind::DoublyList: return s.circular ? "Circular doubly linked list" : "Doubly linked list";
    case Kind::Tree:       return s.slots.size() == 2 ? "Binary tree" : "Tree";
    case Kind::Graph:      return "Linked nodes";
    case Kind::Single:     return "Single node";
    }
    return "";
}

inline bool DrawnAsList(const Structure& s)
{
    return s.kind == Kind::List || s.kind == Kind::DoublyList || (s.kind == Kind::Single && s.slots.size() == 1);
}

// The pointer fields of a node: next / left, right / ... and prev or parent.
inline std::vector<size_t> PointerFields(const Structure& s)
{
    std::vector<size_t> all = s.slots;
    if (s.backSlot >= 0) all.push_back(static_cast<size_t>(s.backSlot));
    return all;
}

// The log has no field names, so they come from the shape: "next", "left", ...
inline std::string FieldName(const Structure& s, size_t offset)
{
    const bool list = DrawnAsList(s);
    if (s.backSlot >= 0 && offset == static_cast<size_t>(s.backSlot)) return list ? "prev" : "parent";
    if (list) return "next";
    const size_t k = std::find(s.slots.begin(), s.slots.end(), offset) - s.slots.begin();
    if (s.slots.size() == 2) return k == 0 ? "left" : "right";
    return "link " + std::to_string(k + 1);
}

// Where the mark of a child that does not exist goes, measured from the middle of a tree
// node: left and right below it. 'distance' is how far from the middle.
inline ImVec2 MissingChildAt(size_t k, size_t count, float distance)
{
    const float angle = count > 1 ? -0.66f + 1.32f * k / (count - 1) : 0.0f; // 0 = straight down
    return ImVec2(std::sin(angle) * distance, std::cos(angle) * distance);
}

inline const char* SlotText(Slot slot)
{
    return slot == Slot::Null ? "NULL" : slot == Slot::Unset ? "never set" : "not a valid address";
}

// ---------------------------------------------------------------- tree positions

// Gives every node of a tree a column and a depth. Two subtrees are moved together until
// they almost touch, and the parent goes in the middle of them. An only child is moved to
// its own side, so left and right can always be told apart.
class TreeLayout {
public:
    std::unordered_map<int, ImVec2> pos;  // x in node widths, y = depth
    int depth = 0;

    TreeLayout(const MemLog& memLog, const Structure& structure) : log(memLog), s(structure)
    {
        inside.assign(log.blocks.size(), false);
        for (int n : s.nodes) inside[n] = true;

        const Outline all = Place(s.nodes[0], 0);
        SetPositions(s.nodes[0], -*std::min_element(all.left.begin(), all.left.end()), 0);
    }

private:
    // The leftmost and rightmost node of every level, measured from the root of a subtree.
    struct Outline { std::vector<float> left, right; };
    struct Child { int node; float x; };

    const MemLog& log;
    const Structure& s;
    std::vector<bool> inside;
    std::unordered_map<int, std::vector<Child>> children;
    size_t room = MAX_DRAWN;

    bool CanPlace(int node) const { return node >= 0 && inside[node] && !children.count(node) && room > 0; }

    // How far 'right' has to move so that no level of it touches 'left'. A child may also
    // not go under a node of the other subtree: the straight line to it would cross that node.
    static float Distance(const Outline& left, const Outline& right)
    {
        const size_t a = left.right.size(), b = right.left.size();
        float distance = -FLT_MAX;
        for (size_t d = 0; d < std::min(a, b); ++d) {
            distance = std::max(distance, left.right[d] - right.left[d] + 1.0f);
            if (d + 1 < a) distance = std::max(distance, left.right[d + 1] - right.left[d] + 0.5f);
            if (d + 1 < b) distance = std::max(distance, left.right[d] - right.left[d + 1] + 0.5f);
        }
        return distance;
    }

    // Adds a subtree at 'x' to the right of the ones already in 'all'.
    static void Join(Outline& all, const Outline& next, float x)
    {
        for (size_t d = 0; d < next.left.size(); ++d) {
            if (d < all.left.size()) {
                all.right[d] = next.right[d] + x;
            }
            else {
                all.left.push_back(next.left[d] + x);
                all.right.push_back(next.right[d] + x);
            }
        }
    }

    Outline Place(int node, int level)
    {
        --room;
        children[node];                   // marks it as visited
        depth = std::max(depth, level);

        Outline below;
        std::vector<Child> placed;
        size_t side = 0;
        for (size_t k = 0; k < s.slots.size(); ++k) {
            const int child = LinkAt(log, node, s.slots[k]);
            if (!CanPlace(child)) continue;
            const Outline part = Place(child, level + 1);
            const float x = placed.empty() ? 0.0f : Distance(below, part);
            Join(below, part, x);
            placed.push_back({ child, x });
            side = k;
        }

        float middle = 0.0f;
        if (placed.size() > 1) middle = (placed.front().x + placed.back().x) / 2;
        else if (placed.size() == 1 && s.slots.size() == 2) middle = side == 0 ? 0.5f : -0.5f;

        Outline result;
        result.left.push_back(0.0f);
        result.right.push_back(0.0f);
        for (float x : below.left) result.left.push_back(x - middle);
        for (float x : below.right) result.right.push_back(x - middle);
        for (Child& c : placed) c.x -= middle;
        children[node] = placed;
        return result;
    }

    void SetPositions(int node, float x, int level)
    {
        pos[node] = ImVec2(x, static_cast<float>(level));
        for (const Child& c : children[node]) SetPositions(c.node, x + c.x, level + 1);
    }
};

// ---------------------------------------------------------------- building the scene

class SceneBuilder {
public:
    // 'width' is how wide a row of a list may be before it continues on the next one.
    SceneBuilder(const MemLog& memLog, const Analysis& found, float width) : log(memLog), analysis(found), rowWidth(width) {}

    Scene Build()
    {
        scene.leaked = log.state == "exited"; // after a crash the program had no chance to free them
        float y = 0;
        for (const Structure& s : analysis.structures) {
            const ImVec2 origin(0, y + TITLE_H);
            titleX = 0;
            const float height = DrawnAsList(s) ? AddList(s, origin) : AddTree(s, origin);
            AddTitle(s, ImVec2(titleX, y));
            y = origin.y + height + 60.0f;
        }
        if (!analysis.others.empty()) AddOthers(y);
        FindBounds();
        return std::move(scene);
    }

private:
    const MemLog& log;
    const Analysis& analysis;
    float rowWidth;
    float titleX = 0;                // above the first box
    Scene scene;

    void AddNote(ImVec2 pos, NoteKind kind, const std::string& text) { scene.notes.push_back({ pos, kind, text }); }

    SceneArrow& AddArrow(int from, int to, ArrowKind kind, std::vector<ImVec2> points, bool curve = false)
    {
        SceneArrow a;
        a.from = from;
        a.to = to;
        a.kind = kind;
        a.curve = curve;
        a.points = std::move(points);
        scene.arrows.push_back(std::move(a));
        return scene.arrows.back();
    }

    SceneBox& AddBox(int block, BoxRole role, ImVec2 pos, ImVec2 size, const std::vector<size_t>& pointers)
    {
        const MemBlock& b = log.blocks[block];
        SceneBox box;
        box.block = block;
        box.role = role;
        box.pos = pos;
        box.size = size;
        box.address = AddrText(b.addr);
        if (role == BoxRole::ListNode || role == BoxRole::TreeNode) {
            box.title = ValuePreview(log, b, pointers);
            box.valueMissing = box.title == "not set";
        }
        else {
            box.title = BlockName(b);
        }
        scene.boxes.push_back(std::move(box));
        return scene.boxes.back();
    }

    void AddTitle(const Structure& s, ImVec2 pos)
    {
        AddNote(pos, NoteKind::Title, KindName(s));
        std::string text = std::to_string(s.nodes.size()) + (s.nodes.size() == 1 ? " node" : " nodes");
        if (!log.blocks[s.nodes[0]].type.empty()) text += " of type " + log.blocks[s.nodes[0]].type;
        if (s.kind == Kind::Graph) text += ". Some are reached twice, so this is not a tree";
        if (s.nodes.size() > MAX_DRAWN) text += ". Only the first 1000 are drawn";
        AddNote(ImVec2(pos.x, pos.y + 27), NoteKind::Subtitle, text);
    }

    // ------------------------------------------------ lists

    // Where the nodes of one list go. Long lists continue on the next row, like text.
    struct Rows {
        ImVec2 first;                // the first node
        ImVec2 node;                 // size of a node
        size_t perRow = 1, count = 0;

        ImVec2 At(size_t i) const
        {
            return ImVec2(first.x + (i % perRow) * (node.x + GAP), first.y + (i / perRow) * (node.y + ROW_GAP));
        }
        float Under(size_t i) const { return At(i).y + node.y; }
        float Margin() const { return first.x - 28.0f; }
    };

    // As many as fit in the window at a readable size. Very long lists get longer rows,
    // so that the drawing does not become a tall column.
    size_t PerRow(size_t count, float left, float step) const
    {
        const float fits = std::max(3.0f, (rowWidth - left) / step);
        if (count <= fits * 1.25f) return count; // a bit smaller, instead of one lonely node below
        return std::max(static_cast<size_t>(fits), static_cast<size_t>(std::ceil(std::sqrt(count * 0.9))));
    }

    // Height of the next arrow inside a node. With prev there are two arrows.
    static float NextY(const Structure& s) { return s.backSlot >= 0 ? NEXT_Y : LIST_H / 2; }

    float AddList(const Structure& s, ImVec2 origin)
    {
        const bool hasBack = s.backSlot >= 0;
        const std::vector<size_t> pointers = PointerFields(s);

        Rows rows;
        rows.node = ImVec2(BOX_W + CELL * (hasBack ? 2 : 1), LIST_H);
        rows.count = std::min(s.nodes.size(), MAX_DRAWN);
        const float left = s.owner >= 0 ? BOX_W + GAP : 40.0f;
        rows.perRow = PerRow(rows.count, left, rows.node.x + GAP);
        const bool oneRow = rows.count <= rows.perRow;
        rows.first = ImVec2(origin.x + (oneRow && s.owner < 0 ? 0.0f : left), origin.y); // the arrows between rows need space
        if (s.owner < 0) titleX = rows.first.x;

        if (s.owner >= 0) {
            AddBox(s.owner, BoxRole::Owner, origin, ImVec2(BOX_W, LIST_H), {});
            const float y = origin.y + NextY(s);
            AddArrow(s.owner, s.nodes[0], ArrowKind::Owner, { ImVec2(origin.x + BOX_W, y), ImVec2(rows.first.x, y) });
        }

        for (size_t i = 0; i < rows.count; ++i) {
            const MemBlock& b = log.blocks[s.nodes[i]];
            SceneBox& box = AddBox(s.nodes[i], BoxRole::ListNode, rows.At(i), rows.node, pointers);
            box.cells.push_back(ReadSlot(log, b, s.slots[0]));
            box.hasBack = hasBack;
            if (hasBack) box.back = ReadSlot(log, b, static_cast<size_t>(s.backSlot));
            AddNext(s, rows, i);
            if (hasBack) AddPrev(s, rows, i);
        }
        return rows.Under(rows.count - 1) - origin.y + (s.circular ? 24.0f : 0.0f);
    }

    void AddNext(const Structure& s, const Rows& rows, size_t i)
    {
        const int node = s.nodes[i];
        const ImVec2 at = rows.At(i);
        const ImVec2 dot(at.x + rows.node.x - CELL / 2, at.y + NextY(s));

        if (i + 1 < rows.count) {
            const ImVec2 next = rows.At(i + 1);
            if (next.y == at.y) {
                AddArrow(node, s.nodes[i + 1], ArrowKind::Link, { dot, ImVec2(next.x, dot.y) });
                return;
            }
            // to the start of the next row, through the space between the rows
            const float turn = at.x + rows.node.x + 24.0f, lane = rows.Under(i) + 32.0f, y = next.y + NextY(s);
            AddArrow(node, s.nodes[i + 1], ArrowKind::Link,
                     { dot, ImVec2(turn, dot.y), ImVec2(turn, lane), ImVec2(rows.Margin(), lane), ImVec2(rows.Margin(), y), ImVec2(next.x, y) });
            return;
        }
        if (i + 1 < s.nodes.size()) return;  // the rest is not drawn

        // the last node
        int target = -1;
        const Slot next = ReadSlot(log, log.blocks[node], s.slots[0], &target);
        const auto end = s.nodes.begin() + rows.count;
        const auto found = std::find(s.nodes.begin(), end, target);
        if (next == Slot::Link && found != end) {
            AddReturn(s, rows, i, found - s.nodes.begin(), dot);
            return;
        }

        const ImVec2 tip(at.x + rows.node.x + 40.0f, dot.y);
        const bool ok = next == Slot::Null || next == Slot::Link;
        AddArrow(node, target, ok ? ArrowKind::Link : ArrowKind::Bad, { next == Slot::Link ? dot : ImVec2(at.x + rows.node.x, dot.y), tip });
        AddNote(ImVec2(tip.x + 8, tip.y - 11), ok ? NoteKind::Pencil : NoteKind::RedPen,
                next == Slot::Link ? BlockId(log.blocks[target]) : SlotText(next));
    }

    // The last node points back to an earlier one (a circle): go around, underneath.
    void AddReturn(const Structure& s, const Rows& rows, size_t from, size_t to, ImVec2 dot)
    {
        const float lane = rows.Under(from) + 22.0f, targetLane = rows.Under(to) + 22.0f;
        const float x = rows.At(to).x + rows.node.x / 2, margin = rows.Margin() - 10.0f;
        std::vector<ImVec2> route = { dot, ImVec2(dot.x, lane) };
        if (lane != targetLane) {
            route.push_back(ImVec2(margin, lane));
            route.push_back(ImVec2(margin, targetLane));
        }
        route.push_back(ImVec2(x, targetLane));
        route.push_back(ImVec2(x, rows.Under(to)));
        AddArrow(s.nodes[from], s.nodes[to], ArrowKind::Link, route);
    }

    void AddPrev(const Structure& s, const Rows& rows, size_t i)
    {
        const int node = s.nodes[i];
        const ImVec2 at = rows.At(i);
        const ImVec2 dot(at.x + CELL / 2, at.y + PREV_Y);
        const ImVec2 above(at.x, at.y - 29.0f);
        int target = -1;
        const Slot prev = ReadSlot(log, log.blocks[node], static_cast<size_t>(s.backSlot), &target);

        if (i == 0) {
            if (prev == Slot::Unset || prev == Slot::Unknown)
                AddNote(above, NoteKind::RedPen, std::string(prev == Slot::Unset ? "prev was " : "prev is ") + SlotText(prev));
            else if (s.circular && target == s.nodes.back() && s.nodes.size() <= rows.perRow) {
                const float lane = at.y - 14.0f, x = rows.At(rows.count - 1).x + rows.node.x / 2;
                AddArrow(node, target, ArrowKind::Back, { dot, ImVec2(dot.x, lane), ImVec2(x, lane), ImVec2(x, at.y) });
            }
            return;
        }

        const int before = s.nodes[i - 1];
        if (target != before) {
            const std::string is = prev == Slot::Link ? BlockId(log.blocks[target]) : SlotText(prev);
            AddNote(above, NoteKind::RedPen, "prev is " + is + ", not " + BlockId(log.blocks[before]));
            return;
        }

        const ImVec2 old = rows.At(i - 1);
        if (old.y == at.y) {
            AddArrow(node, before, ArrowKind::Back, { dot, ImVec2(old.x + rows.node.x, dot.y) });
            return;
        }
        // back to the end of the row above
        const float lane = rows.Under(i - 1) + 16.0f, x = old.x + rows.node.x / 2, margin = rows.Margin() + 12.0f;
        AddArrow(node, before, ArrowKind::Back,
                 { dot, ImVec2(margin, dot.y), ImVec2(margin, lane), ImVec2(x, lane), ImVec2(x, rows.Under(i - 1)) });
    }

    // ------------------------------------------------ trees

    float AddTree(const Structure& s, ImVec2 origin)
    {
        const float stepX = TREE_D + 22.0f, stepY = TREE_D + 46.0f, r = TREE_D / 2;
        const std::vector<size_t> pointers = PointerFields(s);
        const TreeLayout tree(log, s);

        // the box of the owner is wider than the root, and must not stick out on the left
        const float left = s.owner >= 0 ? std::max(0.0f, BOX_W / 2 - r - tree.pos.at(s.nodes[0]).x * stepX) : 0.0f;
        const float top = origin.y + (s.owner >= 0 ? LIST_H + 40.0f : 0.0f);
        const auto center = [&](int node) {
            const ImVec2 p = tree.pos.at(node);
            return ImVec2(origin.x + left + p.x * stepX + r, top + p.y * stepY + r);
        };

        if (s.owner >= 0) {
            const float x = center(s.nodes[0]).x;
            AddBox(s.owner, BoxRole::Owner, ImVec2(x - BOX_W / 2, origin.y), ImVec2(BOX_W, LIST_H), {});
            AddArrow(s.owner, s.nodes[0], ArrowKind::Owner, { ImVec2(x, origin.y + LIST_H), ImVec2(x, top) });
        }

        for (int node : s.nodes) {
            if (!tree.pos.count(node)) continue;
            const ImVec2 at = center(node);
            SceneBox& box = AddBox(node, BoxRole::TreeNode, ImVec2(at.x - r, at.y - r), ImVec2(TREE_D, TREE_D), pointers);

            for (size_t slot : s.slots) {
                int child = -1;
                box.cells.push_back(ReadSlot(log, log.blocks[node], slot, &child));
                if (child < 0 || !tree.pos.count(child)) continue;
                const bool below = tree.pos.at(child).y == tree.pos.at(node).y + 1;
                if (child == node) AddLoop(node, at);
                else AddEdge(node, child, ArrowKind::Link, at, center(child), 0, below ? 0.0f : 0.55f);
            }

            // parent pointers would hide the tree, so they appear only for the selected node
            const int parent = s.backSlot >= 0 ? LinkAt(log, node, static_cast<size_t>(s.backSlot)) : -1;
            if (parent >= 0 && parent != node && tree.pos.count(parent))
                AddEdge(node, parent, ArrowKind::Back, at, center(parent), 13.0f, 0).onlySelected = true;
        }
        return top - origin.y + tree.depth * stepY + TREE_D + 18.0f; // the marks of the leaves are below the circles
    }

    // From circle to circle. 'a' and 'b' are the centers. 'aside' moves the line sideways, to
    // leave room for another one, and 'bend' makes it go around the nodes in between.
    SceneArrow& AddEdge(int from, int to, ArrowKind kind, ImVec2 a, ImVec2 b, float aside, float bend)
    {
        const float dx = b.x - a.x, dy = b.y - a.y, length = std::max(1.0f, std::sqrt(dx * dx + dy * dy));
        const ImVec2 along(dx / length, dy / length), side(-along.y, along.x);
        const float r = TREE_D / 2, reach = std::sqrt(r * r - aside * aside);
        const ImVec2 start(a.x + along.x * reach + side.x * aside, a.y + along.y * reach + side.y * aside);
        const ImVec2 end(b.x - along.x * reach + side.x * aside, b.y - along.y * reach + side.y * aside);
        if (bend == 0) return AddArrow(from, to, kind, { start, end });

        const ImVec2 out(side.x * length * bend, side.y * length * bend);
        return AddArrow(from, to, kind, { start, ImVec2(start.x + out.x, start.y + out.y), ImVec2(end.x + out.x, end.y + out.y), end }, true);
    }

    // A node that points to itself.
    void AddLoop(int node, ImVec2 center)
    {
        const float x = center.x + TREE_D * 0.45f, y = TREE_D * 0.2f;
        AddArrow(node, node, ArrowKind::Link,
                 { ImVec2(x, center.y - y), ImVec2(x + 46, center.y - 40), ImVec2(x + 46, center.y + 40), ImVec2(x, center.y + y) }, true);
    }

    // ------------------------------------------------ the rest

    void AddOthers(float y)
    {
        AddNote(ImVec2(0, y), NoteKind::Title, "Other blocks");
        AddNote(ImVec2(0, y + 27), NoteKind::Subtitle, "Not linked to a list or tree");
        const size_t count = std::min(analysis.others.size(), MAX_DRAWN), perRow = std::max<size_t>(1, PerRow(count, 0, BOX_W + 22.0f));
        for (size_t i = 0; i < count; ++i) {
            const ImVec2 pos((i % perRow) * (BOX_W + 22.0f), y + 66.0f + (i / perRow) * (LIST_H + 22.0f));
            AddBox(analysis.others[i], BoxRole::Other, pos, ImVec2(BOX_W, LIST_H), {});
        }
    }

    void Include(ImVec2 corner)
    {
        scene.size = ImVec2(std::max(scene.size.x, corner.x), std::max(scene.size.y, corner.y));
    }

    void FindBounds()
    {
        for (SceneArrow& a : scene.arrows) {
            a.min = a.max = a.points[0];
            for (const ImVec2& p : a.points) {
                a.min = ImVec2(std::min(a.min.x, p.x), std::min(a.min.y, p.y));
                a.max = ImVec2(std::max(a.max.x, p.x), std::max(a.max.y, p.y));
            }
            Include(a.max);
        }
        for (const SceneBox& b : scene.boxes)
            Include(ImVec2(b.pos.x + b.size.x, b.pos.y + b.size.y));
        for (const SceneNote& n : scene.notes) // an estimate of the text width is enough here
            Include(ImVec2(n.pos.x + n.text.size() * (n.kind == NoteKind::Title ? 11.0f : 7.5f), n.pos.y + 22));
    }
};
