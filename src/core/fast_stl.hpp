#pragma once
// Binary STL -> indexed mesh by exact corner matching, closing one- and two-triangle holes as
// Meshmixer does and leaving out collapsed triangles. Files its own reader has to repair further (cracks,
// collapsed holes, non-manifold edges, bad numbers) are refused, so the caller falls back to that reader.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace core {

struct IndexedMesh { std::vector<float> points; std::vector<int32_t> corners; };

enum class StlVerdict { Ok, NotBinary, BadNumber, NonManifold, Crack, SmallHole };

namespace detail {
inline uint64_t Mix(uint64_t h) { h ^= h >> 32; h *= 0xd6e8feb86659fd93ull; h ^= h >> 32; h *= 0xd6e8feb86659fd93ull; return h ^ (h >> 32); }

struct Edges {  // open addressing; value packs forward/backward use counts
    explicit Edges(size_t n) : mask(std::bit_ceil(n * 2) - 1), key(new uint64_t[mask + 1]), used(new uint8_t[mask + 1]()) {}
    size_t slot(uint32_t a, uint32_t b) const {
        const uint64_t k = a < b ? (uint64_t(a) << 32 | b) : (uint64_t(b) << 32 | a);
        size_t i = Mix(k) & mask;
        while (used[i] && key[i] != k) i = (i + 1) & mask;
        if (!used[i]) key[i] = k;
        return i;
    }
    size_t mask;
    std::unique_ptr<uint64_t[]> key;
    std::unique_ptr<uint8_t[]> used;
};

inline void DropUnusedPoints(IndexedMesh& m) {
    std::vector<int32_t> moved(m.points.size() / 3, -1);
    for (int32_t c : m.corners) moved[size_t(c)] = 0;
    int32_t count = 0;
    for (size_t i = 0; i < moved.size(); ++i) {
        if (moved[i] < 0) continue;
        std::copy_n(&m.points[i * 3], 3, &m.points[size_t(count) * 3]);
        moved[i] = count++;
    }
    m.points.resize(size_t(count) * 3);
    for (int32_t& c : m.corners) c = moved[size_t(c)];
}

// Fills next[b] = a for every open edge a->b, the corners on a rim, and those on two rims at once.
// False when an edge has more than one triangle on the same side.
inline bool FindRims(const IndexedMesh& m, std::vector<int32_t>& next, std::vector<int32_t>& rim, std::vector<int32_t>& pinched) {
    Edges edges(m.corners.size());
    for (size_t t = 0; t < m.corners.size(); t += 3)
        for (size_t c = 0; c < 3; ++c) {
            const auto a = uint32_t(m.corners[t + c]), b = uint32_t(m.corners[t + (c + 1) % 3]);
            uint8_t& u = edges.used[edges.slot(a, b)];
            const uint8_t bit = a < b ? 1 : 2, present = 4;
            if (u & bit) return false;
            u |= bit | present;
        }
    next.assign(m.points.size() / 3, -1);
    rim.clear();
    pinched.clear();
    for (size_t i = 0; i <= edges.mask; ++i) {
        const uint8_t u = edges.used[i] & 3;
        if (u != 1 && u != 2) continue;
        auto a = int32_t(edges.key[i] >> 32), b = int32_t(uint32_t(edges.key[i]));
        if (u == 2) std::swap(a, b);
        if (next[size_t(b)] >= 0) { pinched.push_back(b); continue; }
        next[size_t(b)] = a;
        rim.push_back(b);
    }
    return true;
}

// Gives each separate fan of triangles around a pinched corner its own copy of that corner.
inline void SplitPinched(IndexedMesh& m, const std::vector<int32_t>& pinched) {
    std::unordered_map<int32_t, std::vector<size_t>> fans;  // corner -> positions in m.corners
    for (int32_t p : pinched) fans.try_emplace(p);
    for (size_t i = 0; i < m.corners.size(); ++i)
        if (const auto it = fans.find(m.corners[i]); it != fans.end()) it->second.push_back(i);
    for (auto& [corner, uses] : fans) {
        std::vector<size_t> group(uses.size());
        for (size_t i = 0; i < group.size(); ++i) group[i] = i;
        auto others = [&](size_t use) { const size_t t = use / 3 * 3, c = use % 3; return std::pair{m.corners[t + (c + 1) % 3], m.corners[t + (c + 2) % 3]}; };
        for (bool changed = true; changed;) {
            changed = false;
            for (size_t i = 0; i < uses.size(); ++i)
                for (size_t j = 0; j < uses.size(); ++j) {
                    const auto a = others(uses[i]), b = others(uses[j]);
                    if ((a.first == b.second || a.second == b.first) && group[i] != group[j]) { group[i] = group[j] = std::min(group[i], group[j]); changed = true; }
                }
        }
        std::unordered_map<size_t, int32_t> copy{{group.empty() ? 0 : group[0], corner}};
        for (size_t i = 0; i < uses.size(); ++i) {
            const auto [it, added] = copy.try_emplace(group[i], int32_t(m.points.size() / 3));
            if (added) for (size_t k = 0; k < 3; ++k) { const float x = m.points[size_t(corner) * 3 + k]; m.points.push_back(x); }
            m.corners[uses[i]] = it->second;
        }
    }
}
}  // namespace detail

inline StlVerdict ReadBinaryStl(const uint8_t* data, size_t size, IndexedMesh& out) {
    using detail::Mix;
    constexpr size_t kHeader = 84, kTriangle = 50, kSmallLoop = 12;
    if (size < kHeader) return StlVerdict::NotBinary;
    uint32_t n = 0;
    std::memcpy(&n, data + 80, 4);
    if (!n || n > 100'000'000 || size != kHeader + kTriangle * size_t(n)) return StlVerdict::NotBinary;

    const size_t mask = std::bit_ceil(size_t(n) * 2) - 1;
    std::vector<int32_t> table(mask + 1, -1);
    out.points.clear();
    out.corners.resize(size_t(n) * 3);
    out.points.reserve(size_t(n) * 3 / 2 + 64);
    double lengths = 0;
    size_t kept = 0;
    for (uint32_t t = 0; t < n; ++t) {
        float v[9];
        std::memcpy(v, data + kHeader + kTriangle * t + 12, sizeof v);
        int32_t id[3];
        for (int c = 0; c < 3; ++c) {
            float* p = v + 3 * c;
            uint32_t bits[3];
            for (int k = 0; k < 3; ++k) {
                if (!std::isfinite(p[k]) || std::fabs(p[k]) > 1e7f) return StlVerdict::BadNumber;
                p[k] += 0.0f;  // -0 and +0 are the same corner
            }
            std::memcpy(bits, p, sizeof bits);
            size_t i = Mix(Mix(uint64_t(bits[0]) << 32 | bits[1]) + bits[2]) & mask;
            for (;; i = (i + 1) & mask) {
                if (table[i] < 0) {
                    table[i] = int32_t(out.points.size() / 3);
                    out.points.insert(out.points.end(), p, p + 3);
                    break;
                }
                if (!std::memcmp(&out.points[size_t(table[i]) * 3], bits, sizeof bits)) break;
                if (out.points.size() / 3 > mask / 2 + 1) return StlVerdict::NotBinary;
            }
            id[c] = table[i];
        }
        // Two corners in one spot: no area, and its neighbours already share the remaining edge.
        if (id[0] == id[1] || id[1] == id[2] || id[2] == id[0]) continue;
        std::memcpy(&out.corners[3 * kept++], id, sizeof id);
        const float dx = v[3] - v[0], dy = v[4] - v[1], dz = v[5] - v[2];
        lengths += std::sqrt(double(dx) * dx + double(dy) * dy + double(dz) * dz);
    }
    table = {};
    if (!kept) return StlVerdict::NotBinary;
    if (kept < n) {
        out.corners.resize(kept * 3);
        detail::DropUnusedPoints(out);
    }

    std::vector<int32_t> next, rim;
    std::vector<int32_t> pinched;  // corners where two rims touch
    if (!detail::FindRims(out, next, rim, pinched)) return StlVerdict::NonManifold;
    if (!pinched.empty()) {
        detail::SplitPinched(out, pinched);
        if (!detail::FindRims(out, next, rim, pinched) || !pinched.empty()) return StlVerdict::NonManifold;
    }
    const size_t points = out.points.size() / 3;
    const auto distance2 = [&](int32_t a, int32_t b) {
        double sum = 0;
        for (size_t k = 0; k < 3; ++k) { const double d = double(out.points[size_t(a) * 3 + k]) - out.points[size_t(b) * 3 + k]; sum += d * d; }
        return sum;
    };
    std::vector<uint8_t> seen(points, 0);
    for (int32_t start : rim) {
        if (seen[size_t(start)]) continue;
        size_t length = 0;
        double rimLength = 0;
        for (int32_t v = start; v >= 0 && !seen[size_t(v)]; v = next[size_t(v)]) {
            seen[size_t(v)] = 1;
            ++length;
            if (next[size_t(v)] >= 0) rimLength += std::sqrt(distance2(v, next[size_t(v)]));
        }
        if (length == 3) {  // a single missing triangle
            const int32_t b = next[size_t(start)], c = next[size_t(b)];
            out.corners.insert(out.corners.end(), {start, b, c});
        } else if (length == 4) {  // two missing triangles: split along the shorter diagonal
            const int32_t b = next[size_t(start)], c = next[size_t(b)], d = next[size_t(c)];
            if (distance2(start, c) <= distance2(b, d)) out.corners.insert(out.corners.end(), {start, b, c, start, c, d});
            else out.corners.insert(out.corners.end(), {start, b, d, b, c, d});
        } else if (length <= kSmallLoop && rimLength < lengths / double(kept)) return StlVerdict::SmallHole;
    }
    // Rim corners almost on top of each other are a crack the original reader closes.
    if (!rim.empty()) {
        const float tolerance = float(lengths / double(kept) * 0.25), cell = tolerance > 0 ? tolerance : 1e-6f;
        const size_t gridMask = std::bit_ceil(rim.size() * 2) - 1;
        std::vector<int32_t> head(gridMask + 1, -1), chain(rim.size(), -1);
        auto hash = [&](int64_t x, int64_t y, int64_t z) { return Mix(Mix(uint64_t(x) * 73856093u ^ uint64_t(y) * 19349663u) ^ uint64_t(z) * 83492791u) & gridMask; };
        for (size_t r = 0; r < rim.size(); ++r) {
            const float* p = &out.points[size_t(rim[r]) * 3];
            const auto x = int64_t(std::floor(p[0] / cell)), y = int64_t(std::floor(p[1] / cell)), z = int64_t(std::floor(p[2] / cell));
            for (int64_t dx = -1; dx <= 1; ++dx) for (int64_t dy = -1; dy <= 1; ++dy) for (int64_t dz = -1; dz <= 1; ++dz)
                for (int32_t o = head[hash(x + dx, y + dy, z + dz)]; o >= 0; o = chain[size_t(o)]) {
                    const int32_t a = rim[r], b = rim[size_t(o)];
                    if (next[size_t(a)] == b || next[size_t(b)] == a) continue;
                    const float* q = &out.points[size_t(b) * 3];
                    const float d = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]);
                    if (d > 0 && d < tolerance * tolerance) return StlVerdict::Crack;  // d == 0: copies made by SplitPinched
                }
            const size_t h = hash(x, y, z);
            chain[r] = head[h];
            head[h] = int32_t(r);
        }
    }
    return StlVerdict::Ok;
}

inline std::string PlyHeader(const IndexedMesh& m) {
    return "ply\nformat binary_little_endian 1.0\nelement vertex " + std::to_string(m.points.size() / 3) +
           "\nproperty float x\nproperty float y\nproperty float z\nelement face " + std::to_string(m.corners.size() / 3) +
           "\nproperty list uchar int vertex_indices\nend_header\n";
}
inline std::vector<uint8_t> PlyFaces(const IndexedMesh& m) {
    std::vector<uint8_t> out(m.corners.size() / 3 * 13);
    for (size_t t = 0; t < m.corners.size() / 3; ++t) { out[t * 13] = 3; std::memcpy(&out[t * 13 + 1], &m.corners[t * 3], 12); }
    return out;
}

}  // namespace core
