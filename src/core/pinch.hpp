#pragma once
// Hands Extrude the selection from selection.hpp instead of the one that touches itself.
#include "brush.hpp"
#include "selection.hpp"

namespace core {

struct IntNode { IntNode *left, *parent, *right; uint8_t black, head; int value; };  // std::set<int> as MSVC lays it out
struct IntSet { IntNode* head; size_t size; };
static_assert(offsetof(IntNode, black) == 0x18 && offsetof(IntNode, value) == 0x1C);

inline std::vector<int> Read(const IntSet& set) {
    std::vector<int> out;
    out.reserve(set.size);
    for (const IntNode* n = set.head->left; !n->head && out.size() < set.size;) {
        out.push_back(n->value);
        if (!n->right->head) {
            for (n = n->right; !n->left->head;) n = n->left;
        } else {
            const IntNode* up = n->parent;
            while (!up->head && n == up->right) { n = up; up = up->parent; }
            n = up;
        }
    }
    return out;
}

class ReadOnlySet {  // Extrude copies the set it is given, so nothing here is ever freed by Meshmixer
public:
    explicit ReadOnlySet(const std::vector<int>& sorted) : nodes_(sorted.size() + 1), set_{nodes_.data(), sorted.size()} {
        IntNode* head = set_.head;
        *head = {head, head, head, 1, 1, 0};
        size_t full = 0;  // levels without a gap; a deeper node is red, which keeps the tree a valid one
        while ((size_t(2) << full) - 1 <= sorted.size()) ++full;
        head->parent = build(sorted, 0, sorted.size(), head, 0, full);
        if (sorted.empty()) return;
        head->left = head->right = head->parent;
        while (!head->left->left->head) head->left = head->left->left;
        while (!head->right->right->head) head->right = head->right->right;
    }
    ReadOnlySet(const ReadOnlySet&) = delete;
    ReadOnlySet& operator=(const ReadOnlySet&) = delete;
    IntSet* get() { return &set_; }

private:
    IntNode* build(const std::vector<int>& v, size_t from, size_t to, IntNode* parent, size_t depth, size_t full) {
        if (from == to) return set_.head;
        const size_t middle = from + (to - from) / 2;
        IntNode* n = &nodes_[middle + 1];
        *n = {nullptr, parent, nullptr, uint8_t(depth < full), 0, v[middle]};
        n->left = build(v, from, middle, n, depth + 1, full);
        n->right = build(v, middle + 1, to, n, depth + 1, full);
        return n;
    }
    std::vector<IntNode> nodes_;
    IntSet set_;
};

using StartExtrude = bool(__fastcall*)(uint8_t* extruder, IntSet* selection, uint8_t hint);
inline StartExtrude g_startExtrude = nullptr;
inline void* g_meshClass = nullptr;
inline void (*g_pinchLog)(const std::string&) = nullptr;

inline bool ReadTriangles(uint8_t* extruder, std::vector<Corners>& out) {
    uint8_t* holder = *reinterpret_cast<uint8_t**>(extruder + 0x30);
    uint8_t* mesh = holder ? *reinterpret_cast<uint8_t**>(holder + 0x38) : nullptr;
    if (!mesh || *reinterpret_cast<void**>(mesh) != g_meshClass) return false;
    void** const calls = *reinterpret_cast<void***>(mesh);
    const auto corners = reinterpret_cast<void(__fastcall*)(void*, int, int*)>(calls[0x50 / 8]);
    const auto limit = reinterpret_cast<unsigned(__fastcall*)(void*)>(calls[0x60 / 8]);
    const auto exists = reinterpret_cast<bool(__fastcall*)(void*, int)>(calls[0x68 / 8]);
    out.assign(limit(mesh), Corners{-1, -1, -1});
    for (size_t t = 0; t < out.size(); ++t)
        if (exists(mesh, int(t))) corners(mesh, int(t), out[t].data());
    return true;
}

inline bool __fastcall StartExtrudeUnpinched(uint8_t* extruder, IntSet* selection, uint8_t hint) {
    std::vector<Corners> mesh;
    if (selection->size && ReadTriangles(extruder, mesh)) {
        const std::vector<int> before = Read(*selection);
        if (!before.empty() && before.front() >= 0 && size_t(before.back()) < mesh.size()) {
            PinchFix fix(mesh, before);
            if (fix.run()) {
                const std::vector<int> after = fix.selection();
                if (g_pinchLog) g_pinchLog("Extrude: selection opened up where it touched itself, " + std::to_string(before.size()) + " to " + std::to_string(after.size()) + " triangles.");
                ReadOnlySet opened(after);
                return g_startExtrude(extruder, opened.get(), hint);
            }
        }
    }
    return g_startExtrude(extruder, selection, hint);
}

inline bool PatchExtrudeSelection(uint8_t* base, void (*log)(const std::string&)) {
    uint8_t *const site = base + 0x80B471, *const start = base + 0x9B78B0;
    g_startExtrude = reinterpret_cast<StartExtrude>(start);
    g_meshClass = base + 0x13350D0;
    g_pinchLog = log;
    uint8_t* stub = StubTo(site, reinterpret_cast<const void*>(&StartExtrudeUnpinched));
    // A whole surface may touch itself at a point: the base is built well there, only a check is against it.
    const auto address = [](const void* p) { const auto* b = reinterpret_cast<const uint8_t*>(&p); return std::vector<uint8_t>(b, b + 8); };
    return stub && WriteCode(base + 0x138EC58, address(base + 0x833150), address(base + 0x9BE5B0)) && WriteCode(site, Assembler(site).jump({0xE8}, start).code(), Assembler(site).jump({0xE8}, stub).code());
}

}  // namespace core
