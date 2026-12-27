#pragma once
// Reads the 2nd year log and works out which blocks form lists and trees.
// No ImGui in here: this file only deals with the data, memviz_draw.h draws it.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

// One malloc'd block that has not been freed.
struct MemBlock {
    int id = 0;                       // 1 = first malloc of the program
    uint64_t addr = 0;
    size_t size = 0;
    int line = 0;
    std::vector<unsigned char> bytes; // contents when the log was saved
    std::string expr;                 // "sizeof(Node)"
    std::string type;                 // "Node", or empty if expr is not a plain sizeof(type)
    std::string file;
};

struct MemLog {
    std::string state;                // running, exited or crashed
    unsigned long allocs = 0, frees = 0;
    size_t ptrSize = 8;
    std::vector<MemBlock> blocks;     // in allocation order
    std::unordered_map<uint64_t, int> byAddr;
};

// What a pointer-sized field holds.
enum class Slot { Null, Unset, Link, Unknown };

enum class ViewMode { Auto, List, Tree };
enum class Kind { List, DoublyList, Tree, Graph, Single };

struct Structure {
    Kind kind = Kind::List;
    bool circular = false;
    std::vector<int> nodes;           // indices into MemLog::blocks, nodes[0] = head / root
    std::vector<size_t> slots;        // offsets of next, or of left and right
    int backSlot = -1;                // offset of prev / parent, -1 if there is none
    int owner = -1;                   // block outside the structure that points to nodes[0]
};

struct Analysis {
    std::vector<Structure> structures;
    std::vector<int> others;          // blocks that belong to no structure
};

//parsing

// "sizeof(struct Node)" -> "Node". Anything that is not a plain type -> "".
inline std::string TypeFromExpr(const std::string& expr)
{
    std::string s = expr;
    const auto trim = [](std::string& t) {
        while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.pop_back();
        size_t i = 0;
        while (i < t.size() && (t[i] == ' ' || t[i] == '\t')) ++i;
        t.erase(0, i);
    };

    trim(s);
    if (s.rfind("sizeof", 0) != 0) return "";
    s.erase(0, 6);
    trim(s);
    if (s.size() < 3 || s.front() != '(' || s.back() != ')') return "";
    s = s.substr(1, s.size() - 2);
    trim(s);
    if (s.rfind("struct ", 0) == 0) { s.erase(0, 7); trim(s); }

    if (s.empty()) return "";
    for (char c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') return "";
    return s;
}

inline bool ParseNodeLog(const std::filesystem::path& filename, MemLog& out)
{
    std::ifstream file(filename);
    if (!file.is_open()) return false;

    MemLog log;
    std::string line;

    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();

        std::stringstream ss(line);
        std::string tag;
        std::getline(ss, tag, ',');

        try {
            if (tag == "RUN") {
                std::string allocs, frees, ptr;
                std::getline(ss, log.state, ',');
                std::getline(ss, allocs, ',');
                std::getline(ss, frees, ',');
                std::getline(ss, ptr);
                log.allocs = std::stoul(allocs);
                log.frees = std::stoul(frees);
                log.ptrSize = std::stoul(ptr) == 4 ? 4 : 8;
            }
            else if (tag == "BLOCK") {
                std::string id, addr, size, src, hex;
                MemBlock b;
                std::getline(ss, id, ',');
                std::getline(ss, addr, ',');
                std::getline(ss, size, ',');
                std::getline(ss, src, ',');
                std::getline(ss, hex, ',');
                std::getline(ss, b.expr, ',');
                std::getline(ss, b.file);      // last, because a path may contain commas
                b.id = std::stoi(id);
                b.addr = std::stoull(addr, nullptr, 16);
                b.size = std::stoull(size);
                b.line = std::stoi(src);
                for (size_t i = 0; i + 1 < hex.size(); i += 2)
                    b.bytes.push_back(static_cast<unsigned char>(std::stoi(hex.substr(i, 2), nullptr, 16)));
                b.type = TypeFromExpr(b.expr);

                log.byAddr[b.addr] = static_cast<int>(log.blocks.size());
                log.blocks.push_back(std::move(b));
            }
        }
        catch (...) {
            // ignore malformed rows, e.g. if the log is read while it is being written
        }
    }

    out = std::move(log);
    return true;
}

//  reading fields

// Reads the pointer-sized field at 'offset'. 'target' is set only for Slot::Link.
inline Slot ReadSlot(const MemLog& log, const MemBlock& b, size_t offset, int* target = nullptr)
{
    if (offset + log.ptrSize > b.bytes.size()) return Slot::Unknown;

    uint64_t value = 0;
    std::memcpy(&value, b.bytes.data() + offset, log.ptrSize);
    if (value == 0) return Slot::Null;
    if (value == (log.ptrSize == 8 ? 0xCDCDCDCDCDCDCDCDull : 0xCDCDCDCDull)) return Slot::Unset;

    const auto it = log.byAddr.find(value);
    if (it == log.byAddr.end()) return Slot::Unknown;
    if (target) *target = it->second;
    return Slot::Link;
}

// The block that the field at 'offset' points to, or -1.
inline int LinkAt(const MemLog& log, int block, size_t offset)
{
    int target = -1;
    ReadSlot(log, log.blocks[block], offset, &target);
    return target;
}

// Best guess at the data of a node. The log has raw bytes and no field types, so
// this looks at the first field that is not one of the node's own pointers.
inline std::string ValuePreview(const MemLog& log, const MemBlock& b, const std::vector<size_t>& pointers, int depth = 0)
{
    const auto isPointer = [&](size_t o) {
        return std::find(pointers.begin(), pointers.end(), o) != pointers.end();
    };

    size_t at = 0;
    while (isPointer(at)) at += log.ptrSize;
    if (at >= b.bytes.size()) return "";

    size_t end = at;                  // where the data stops: the next own pointer, or the end
    while (end < b.bytes.size() && !isPointer(end)) ++end;

    const unsigned char* p = b.bytes.data() + at;
    const size_t n = end - at;

    // a pointer to data stored in another block, like char *name
    int target = -1;
    if (depth == 0 && n >= log.ptrSize && ReadSlot(log, b, at, &target) == Slot::Link)
        return ValuePreview(log, log.blocks[target], {}, 1);

    // text
    size_t len = 0;
    while (len < n && ((p[len] >= 32 && p[len] < 127))) ++len;
    if (len >= 2 && len < n && p[len] == 0)
        return "\"" + std::string(reinterpret_cast<const char*>(p), len) + "\"";

    if (n < 4) return n > 0 ? std::to_string(p[0]) : "";

    int32_t i32 = 0;
    uint32_t low = 0, high = 0;
    std::memcpy(&i32, p, 4);
    std::memcpy(&low, p, 4);
    if (n >= 8) std::memcpy(&high, p + 4, 4);
    char buf[64];

    // double: only if the upper half was written too (padding keeps the fill bytes)
    if (n >= 8 && high != 0 && high != 0xCDCDCDCDu) {
        double d = 0;
        std::memcpy(&d, p, 8);
        if (std::isfinite(d) && std::fabs(d) > 1e-6 && std::fabs(d) < 1e12) {
            std::snprintf(buf, sizeof(buf), "%g", d);
            return buf;
        }
    }

    if (low == 0xCDCDCDCDu) return "not set";

    // a single char followed by padding
    if (p[1] == 0xCD && p[2] == 0xCD && p[3] == 0xCD) {
        if (p[0] >= 32 && p[0] < 127) return std::string("'") + static_cast<char>(p[0]) + "'";
        return std::to_string(p[0]);
    }

    if (i32 > 10000000 || i32 < -10000000) {
        float f = 0;
        std::memcpy(&f, p, 4);
        if (std::isfinite(f) && std::fabs(f) > 1e-4f && std::fabs(f) < 1e7f) {
            std::snprintf(buf, sizeof(buf), "%g", f);
            return buf;
        }
    }
    return std::to_string(i32);
}

//  analysis

// Blocks of the same type, and the fields that link them to each other.
struct NodeGroup {
    std::vector<int> members;
    std::vector<size_t> links;
};

inline void FindLinks(const MemLog& log, const std::vector<int>& groupOf, int g, NodeGroup& group)
{
    group.links.clear();
    const size_t size = log.blocks[group.members[0]].bytes.size();
    for (size_t o = 0; o + log.ptrSize <= size; o += log.ptrSize) {
        for (int m : group.members) {
            const int t = LinkAt(log, m, o);
            if (t >= 0 && groupOf[t] == g) { group.links.push_back(o); break; }
        }
    }
}

// Puts blocks of the same type together. The type comes from malloc(sizeof(Type));
// blocks without one (malloc(sizeof *p)) are matched by how they link to each other.
inline std::vector<NodeGroup> GroupBlocks(const MemLog& log, std::vector<int>& groupOf)
{
    std::vector<NodeGroup> groups;
    std::map<std::pair<std::string, size_t>, int> known;
    groupOf.assign(log.blocks.size(), -1);

    for (int i = 0; i < static_cast<int>(log.blocks.size()); ++i) {
        const MemBlock& b = log.blocks[i];
        const auto key = std::make_pair(b.type.empty() ? "?" + b.expr : b.type, b.size);
        const auto added = known.emplace(key, static_cast<int>(groups.size()));
        if (added.second) groups.emplace_back();
        groupOf[i] = added.first->second;
        groups[groupOf[i]].members.push_back(i);
    }

    for (int g = 0; g < static_cast<int>(groups.size()); ++g)
        FindLinks(log, groupOf, g, groups[g]);

    // Two groups can only be the same type if every link field holds a pointer (or NULL)
    // in all their members. List { head; length } fails this: length is not a pointer.
    const auto sameLayout = [&](const NodeGroup& a, const NodeGroup& b, size_t offset) {
        std::vector<size_t> links = { offset };
        links.insert(links.end(), a.links.begin(), a.links.end());
        links.insert(links.end(), b.links.begin(), b.links.end());
        for (const NodeGroup* group : { &a, &b })
            for (int m : group->members)
                for (size_t o : links)
                    if (ReadSlot(log, log.blocks[m], o) == Slot::Unknown) return false;
        return true;
    };

    for (bool merged = true; merged;) {
        merged = false;
        for (int i = 0; i < static_cast<int>(log.blocks.size()) && !merged; ++i) {
            const MemBlock& b = log.blocks[i];
            for (size_t o = 0; o + log.ptrSize <= b.bytes.size() && !merged; o += log.ptrSize) {
                const int t = LinkAt(log, i, o);
                if (t < 0) continue;
                const int from = groupOf[i], to = groupOf[t];
                if (from == to || b.size != log.blocks[t].size) continue;
                if (!b.type.empty() && !log.blocks[t].type.empty()) continue; // two different named types
                if (!sameLayout(groups[from], groups[to], o)) continue;

                for (int m : groups[to].members) groupOf[m] = from;
                auto& members = groups[from].members;
                members.insert(members.end(), groups[to].members.begin(), groups[to].members.end());
                std::sort(members.begin(), members.end());
                groups[to] = NodeGroup();
                FindLinks(log, groupOf, from, groups[from]);
                merged = true;
            }
        }
    }
    return groups;
}

inline Analysis Analyze(const MemLog& log, ViewMode mode = ViewMode::Auto)
{
    Analysis result;
    std::vector<int> groupOf;
    const std::vector<NodeGroup> groups = GroupBlocks(log, groupOf);
    const int count = static_cast<int>(log.blocks.size());
    std::vector<bool> used(count, false);

    for (int g = 0; g < static_cast<int>(groups.size()); ++g) {
        const std::vector<int>& members = groups[g].members;
        std::vector<size_t> fwd = groups[g].links;
        if (members.empty() || fwd.empty()) continue;

        const auto linkTo = [&](int block, size_t offset) {
            const int t = LinkAt(log, block, offset);
            return (t >= 0 && groupOf[t] == g) ? t : -1;
        };
        const auto countLinks = [&](size_t offset) {
            int n = 0;
            for (int m : members) n += linkTo(m, offset) >= 0;
            return n;
        };

        // Blocks of other types that point into this group, e.g. List { Node *head; }.
        // If several do, the first pointer of the earliest block wins.
        std::map<int, int> ownerOf;
        int entry = -1;
        for (int i = 0; i < count; ++i) {
            if (groupOf[i] == g) continue;
            for (size_t o = 0; o + log.ptrSize <= log.blocks[i].bytes.size(); o += log.ptrSize) {
                const int t = LinkAt(log, i, o);
                if (t < 0 || groupOf[t] != g) continue;
                ownerOf.emplace(t, i);
                if (entry < 0) entry = t;
            }
        }

        // A back pointer (prev or parent) undoes some other link: x->prev->next == x.
        std::vector<size_t> back;
        for (size_t b : fwd) {
            int undone = 0;
            for (int m : members) {
                const int t = linkTo(m, b);
                if (t < 0) continue;
                for (size_t a : fwd)
                    if (a != b && linkTo(t, a) == m) { ++undone; break; }
            }
            if (undone > 0 && undone * 2 >= countLinks(b)) back.push_back(b);
        }

        // Fields next to 'offset' that are NULL or never set in every node: the unused
        // side of a tree that only ever grew in one direction. If the very first field was
        // never set in any node, it is more likely to be data the student did not fill in.
        const auto emptySides = [&](size_t offset) {
            std::vector<size_t> sides;
            for (size_t o : { offset + log.ptrSize, offset - log.ptrSize }) {
                if (o + log.ptrSize > log.blocks[members[0]].bytes.size() || o > offset + log.ptrSize) continue;
                if (std::binary_search(groups[g].links.begin(), groups[g].links.end(), o)) continue;
                bool any = false, all = true;
                for (int m : members) {
                    const Slot s = ReadSlot(log, log.blocks[m], o);
                    any = any || s == Slot::Null || (s == Slot::Unset && o > 0);
                    all = all && (s == Slot::Null || s == Slot::Unset);
                }
                if (any && all) sides.push_back(o);
            }
            return sides;
        };

        Structure proto;
        if (!back.empty()) {
            size_t pick = back.back();
            if (fwd.size() == 2 && back.size() == 2) {
                // next and prev undo each other, so decide which one leads away from the head
                const size_t a = fwd[0], b = fwd[1];
                const auto isTarget = [&](int node, size_t offset) {
                    for (int m : members)
                        if (linkTo(m, offset) == node) return true;
                    return false;
                };
                if (countLinks(a) != countLinks(b))
                    pick = countLinks(a) < countLinks(b) ? a : b;
                else if (entry >= 0 && isTarget(entry, a) != isTarget(entry, b))
                    pick = isTarget(entry, a) ? a : b;
            }
            else {
                // left, right and parent: every child has a parent link, so it is the most used
                for (size_t b : back)
                    if (countLinks(b) > countLinks(pick)) pick = b;
            }
            proto.backSlot = static_cast<int>(pick);
            fwd.erase(std::find(fwd.begin(), fwd.end(), pick));
        }

        if (fwd.size() == 1) {
            const std::vector<size_t> sides = emptySides(fwd[0]);
            const bool tree = mode == ViewMode::Tree || (mode == ViewMode::Auto && !sides.empty());
            if (tree && !sides.empty()) {
                fwd.push_back(sides[0]);
                std::sort(fwd.begin(), fwd.end());
            }
            proto.kind = tree ? Kind::Tree : proto.backSlot >= 0 ? Kind::DoublyList : Kind::List;
        }
        else if (mode == ViewMode::List) {
            fwd.resize(1);
            proto.kind = proto.backSlot >= 0 ? Kind::DoublyList : Kind::List;
        }
        else {
            proto.kind = Kind::Tree;
        }
        proto.slots = fwd;

        std::map<int, int> incoming;
        for (int m : members)
            for (size_t o : fwd) {
                const int t = linkTo(m, o);
                if (t >= 0) ++incoming[t];
            }

        const auto collect = [&](int root) {
            Structure s = proto;
            const auto owner = ownerOf.find(root);
            if (owner != ownerOf.end()) s.owner = owner->second;

            bool looped = false, shared = false;
            std::vector<int> stack = { root };
            while (!stack.empty()) {
                const int n = stack.back();
                stack.pop_back();
                if (used[n]) { shared = true; looped = looped || n == root; continue; }
                used[n] = true;
                s.nodes.push_back(n);
                for (size_t k = fwd.size(); k-- > 0;) {
                    const int t = linkTo(n, fwd[k]);
                    if (t >= 0) stack.push_back(t);
                }
            }
            if (s.kind == Kind::Tree) { if (shared) s.kind = Kind::Graph; }
            else s.circular = looped;
            result.structures.push_back(s);
        };

        for (int m : members)
            if (!incoming.count(m)) collect(m);
        if (entry >= 0 && !used[entry]) collect(entry);  // circular: start where the owner points
        for (int m : members)
            if (!used[m]) collect(m);
    }

    // A list or tree with one node has no links yet. It is recognised by another block,
    // like List, pointing at it. Its NULL fields are assumed to be its pointers.
    for (int i = 0; i < count; ++i) {
        if (used[i]) continue;
        for (size_t o = 0; o + log.ptrSize <= log.blocks[i].bytes.size(); o += log.ptrSize) {
            const int t = LinkAt(log, i, o);
            if (t < 0 || t == i || used[t] || log.blocks[t].type.empty()) continue;

            Structure s;
            s.kind = Kind::Single;
            s.owner = i;
            s.nodes = { t };
            for (size_t k = 0; k + log.ptrSize <= log.blocks[t].bytes.size(); k += log.ptrSize)
                if (ReadSlot(log, log.blocks[t], k) == Slot::Null) s.slots.push_back(k);
            if (s.slots.empty()) continue;
            used[t] = true;
            result.structures.push_back(s);
        }
    }

    // A block that only holds the head/root is drawn with its structure.
    std::vector<bool> shown = used;
    for (const Structure& s : result.structures)
        if (s.owner >= 0) shown[s.owner] = true;
    for (int i = 0; i < count; ++i)
        if (!shown[i]) result.others.push_back(i);

    return result;
}
