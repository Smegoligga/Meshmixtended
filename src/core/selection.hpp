#pragma once
// When the edge of a selection comes back to the same point, such as two holes that touch at one corner,
// Extrude paints the whole selection dark red and does nothing. A person can hardly see that corner, let
// alone fix it. Here the few triangles around it are added to what gets extruded. It does the same with a
// patch that ends partly at the open edge of the scan, because it builds no wall there. Such a patch is
// taken one row of triangles back from that edge.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace core {

using Corners = std::array<int, 3>;

class PinchFix {
public:
    // corners[t] is triangle t of the mesh, {-1, -1, -1} where there is none
    PinchFix(const std::vector<Corners>& corners, const std::vector<int>& selected)
        : corners_(corners), state_(corners.size(), Out) {
        for (const int t : selected) state_[size_t(t)] = In;
    }

    bool run() {  // false when there was nothing to fix
        list();
        std::vector<int> suspects;
        for (int p = 0; p + 1 < int(first_.size()); ++p)
            if (pinched(p)) suspects.push_back(p);
        bool any = false;
        while (!suspects.empty()) {  // triangles are only added, so this ends
            label();
            std::vector<int> next;
            for (const int p : suspects)
                for (const int t : close(p)) next.insert(next.end(), corners_[size_t(t)].begin(), corners_[size_t(t)].end());
            any |= !next.empty();
            std::sort(next.begin(), next.end());
            next.erase(std::unique(next.begin(), next.end()), next.end());
            suspects.clear();
            for (const int p : next) if (pinched(p)) suspects.push_back(p);
        }
        any |= trim();
        return any && std::any_of(state_.begin(), state_.end(), [](State s) { return s != Out; });
    }

    std::vector<int> selection() const {
        std::vector<int> out;
        for (size_t t = 0; t < state_.size(); ++t)
            if (in(int(t))) out.push_back(int(t));
        return out;
    }

private:
    enum State : uint8_t { Out, In };
    using Fan = std::vector<int>;

    bool in(int t) const { return state_[size_t(t)] != Out; }

    void list() {  // the triangles around every point
        int points = 0;
        for (const auto& c : corners_) points = std::max({points, c[0] + 1, c[1] + 1, c[2] + 1});
        first_.assign(size_t(points) + 1, 0);
        for (const auto& c : corners_)
            for (const int p : c)
                if (p >= 0) ++first_[size_t(p) + 1];
        for (size_t p = 1; p < first_.size(); ++p) first_[p] += first_[p - 1];
        around_.resize(first_.back());
        auto next = first_;
        for (size_t t = 0; t < corners_.size(); ++t)
            for (const int p : corners_[t])
                if (p >= 0) around_[next[size_t(p)]++] = int(t);
    }

    template <class Counts>
    int openSides(int p, Counts counts) {  // sides around this point with a triangle on one side only
        rim_.clear();
        for (size_t i = first_[size_t(p)]; i < first_[size_t(p) + 1]; ++i) {
            if (!counts(around_[i])) continue;
            for (const int q : corners_[size_t(around_[i])]) {
                if (q == p) continue;
                const auto twin = std::find(rim_.begin(), rim_.end(), q);
                if (twin == rim_.end()) rim_.push_back(q);
                else { *twin = rim_.back(); rim_.pop_back(); }
            }
        }
        return int(rim_.size());
    }
    bool pinched(int p) { return openSides(p, [&](int t) { return in(t); }) > 2; }  // the edge should pass once

    bool sideBySide(int a, int b, int p) const {
        for (const int q : corners_[size_t(a)])
            if (q != p && std::find(corners_[size_t(b)].begin(), corners_[size_t(b)].end(), q) != corners_[size_t(b)].end()) return true;
        return false;
    }

    std::vector<Fan> fans(int p, Fan rest) const {  // groups of neighbours, the largest first
        std::vector<Fan> out;
        while (!rest.empty()) {
            Fan fan{rest.back()};
            rest.pop_back();
            for (size_t i = 0; i < fan.size(); ++i)
                for (size_t j = rest.size(); j-- > 0;)
                    if (sideBySide(fan[i], rest[j], p)) { fan.push_back(rest[j]); rest.erase(rest.begin() + ptrdiff_t(j)); }
            out.push_back(std::move(fan));
        }
        std::stable_sort(out.begin(), out.end(), [](const Fan& a, const Fan& b) { return a.size() > b.size(); });
        return out;
    }

    Fan selected(const Fan& all) const {
        Fan out;
        for (const int t : all) if (in(t)) out.push_back(t);
        return out;
    }

    void label() {  // selected triangles that hang together by their sides are one patch
        patch_.assign(corners_.size(), -1);
        patches_ = 0;
        std::vector<int> walk;
        for (size_t seed = 0; seed < corners_.size(); ++seed) {
            if (!in(int(seed)) || patch_[seed] >= 0) continue;
            const int id = patches_++;
            patch_[seed] = id;
            walk.assign(1, int(seed));
            while (!walk.empty()) {
                const int t = walk.back();
                walk.pop_back();
                const Corners& c = corners_[size_t(t)];
                for (int k = 0; k < 3; ++k) {
                    const int p = c[size_t(k)], q = c[size_t((k + 1) % 3)];
                    if (p < 0) continue;
                    for (size_t i = first_[size_t(p)]; i < first_[size_t(p) + 1]; ++i) {
                        const int u = around_[i];
                        const Corners& d = corners_[size_t(u)];
                        if (u == t || (d[0] != q && d[1] != q && d[2] != q)) continue;
                        if (in(u) && patch_[size_t(u)] < 0) { patch_[size_t(u)] = id; walk.push_back(u); }
                    }
                }
            }
        }
    }

    bool samePatchTwice(const std::vector<Fan>& groups) const {  // two patches may share a corner
        for (size_t a = 0; a < groups.size(); ++a)
            for (size_t b = a + 1; b < groups.size(); ++b)
                if (patch_[size_t(groups[a][0])] == patch_[size_t(groups[b][0])]) return true;
        return false;
    }

    Fan close(int p) {  // returns the triangles it added
        Fan added;
        for (const Fan& piece : fans(p, allAround(p))) {  // more than one where two holes of the scan touch
            if (!samePatchTwice(fans(p, selected(piece)))) continue;
            for (const int t : piece) if (!in(t)) { state_[size_t(t)] = In; added.push_back(t); }
        }
        return added;
    }

    Fan allAround(int p) const {
        return Fan(around_.begin() + ptrdiff_t(first_[size_t(p)]), around_.begin() + ptrdiff_t(first_[size_t(p) + 1]));
    }

    bool trim() {
        const int points = int(first_.size()) - 1;
        std::vector<int> edge(size_t(points), -1);  // which open edge of the scan a point is on
        const auto root = [&](int p) {
            while (edge[size_t(p)] != p) p = edge[size_t(p)] = edge[size_t(edge[size_t(p)])];
            return p;
        };
        std::vector<int> edgePoints;
        for (int p = 0; p < points; ++p) if (openSides(p, [](int) { return true; })) { edge[size_t(p)] = p; edgePoints.push_back(p); }
        for (const int p : edgePoints) {
            openSides(p, [](int) { return true; });
            for (const int q : rim_) edge[size_t(root(q))] = root(p);
        }
        bool any = false;
        for (bool changed = true; changed;) {  // triangles are only taken away, so this ends
            changed = false;
            label();
            std::vector<std::pair<int, int>> partly;  // a patch, and an open edge it covers only a part of
            for (const int p : edgePoints)
                for (const Fan& piece : fans(p, allAround(p)))
                    for (const int t : piece)
                        if (in(t) && std::any_of(piece.begin(), piece.end(), [&](int u) { return patch_[size_t(u)] != patch_[size_t(t)]; }))
                            partly.emplace_back(patch_[size_t(t)], root(p));
            std::sort(partly.begin(), partly.end());
            partly.erase(std::unique(partly.begin(), partly.end()), partly.end());
            if (partly.empty() && !any) return false;
            for (const int p : edgePoints)
                for (const int t : allAround(p))
                    if (in(t) && std::binary_search(partly.begin(), partly.end(), std::pair(patch_[size_t(t)], root(p)))) { state_[size_t(t)] = Out; changed = true; }
            label();
            for (int p = 0; p < points; ++p) {
                if (!pinched(p)) continue;
                for (const Fan& piece : fans(p, allAround(p))) {
                    const auto groups = fans(p, selected(piece));
                    if (!samePatchTwice(groups)) continue;
                    for (size_t g = 1; g < groups.size(); ++g)
                        for (const int t : groups[g]) { state_[size_t(t)] = Out; changed = true; }
                }
            }
            any |= changed;
        }
        return any;
    }

    const std::vector<Corners>& corners_;
    std::vector<State> state_;
    std::vector<size_t> first_;
    std::vector<int> around_, rim_, patch_;
    int patches_ = 0;
};

}  // namespace core
