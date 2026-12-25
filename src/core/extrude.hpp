#pragma once
// Extrude along X, Y or Z always goes the plain way of that axis. On a surface that faces the other way,
// such as an upper jaw with its teeth down, the base goes through the teeth and the model ends up inside
// out, which Meshmixer paints in pink stripes. Here the axis is turned to the side the surface faces, as
// "Normal" and "Constant" already do, so a negative offset is always a base behind the scan.
#include "brush.hpp"

namespace core {

struct Extruder { uint8_t before[0x1CC]; int direction; };  // 4 X, 5 Y, 6 Z
struct ExtrudeFrame { uint8_t before[0x60]; float facing[3]; };  // average normal of the selected patch
static_assert(offsetof(Extruder, direction) == 0x1CC && offsetof(ExtrudeFrame, facing) == 0x60);

using PointDirection = float*(__fastcall*)(Extruder*, float* out, void* mesh, void* other, ExtrudeFrame*, unsigned, unsigned);
using PatchDirection = float*(__fastcall*)(Extruder*, float* out, void* mesh, ExtrudeFrame*, unsigned);
inline PointDirection g_pointDirection = nullptr;
inline PatchDirection g_patchDirection = nullptr;

inline float* Turned(const Extruder* tool, float* axis, const ExtrudeFrame* frame) {
    if (tool->direction < 4 || tool->direction > 6) return axis;
    const float* f = frame->facing;
    if (axis[0] * f[0] + axis[1] * f[1] + axis[2] * f[2] < 0)
        for (int i = 0; i < 3; ++i) axis[i] = -axis[i];
    return axis;
}
inline float* __fastcall PointDirectionTurned(Extruder* tool, float* out, void* mesh, void* other, ExtrudeFrame* frame, unsigned a, unsigned b) {
    return Turned(tool, g_pointDirection(tool, out, mesh, other, frame, a, b), frame);
}
inline float* __fastcall PatchDirectionTurned(Extruder* tool, float* out, void* mesh, ExtrudeFrame* frame, unsigned a) {
    return Turned(tool, g_patchDirection(tool, out, mesh, frame, a), frame);
}

inline bool PatchExtrudeAxis(uint8_t* base) {
    uint8_t *const point = base + 0x9BCDE0, *const patch = base + 0x9BCFC0;
    g_pointDirection = reinterpret_cast<PointDirection>(point);
    g_patchDirection = reinterpret_cast<PatchDirection>(patch);
    struct Site { uint8_t *call, *was; const void* now; };
    const Site sites[] = {{base + 0x9BD23E, point, reinterpret_cast<const void*>(&PointDirectionTurned)},
                          {base + 0x9BB3F6, patch, reinterpret_cast<const void*>(&PatchDirectionTurned)},
                          {base + 0x9BCB46, patch, reinterpret_cast<const void*>(&PatchDirectionTurned)},
                          {base + 0x9BD60E, patch, reinterpret_cast<const void*>(&PatchDirectionTurned)}};
    const auto call = [](uint8_t* site, uint8_t* to) { return Assembler(site).jump({0xE8}, to).code(); };
    uint8_t* stubs[4];
    for (int i = 0; i < 4; ++i) {  // all of them or none: half a turn would be worse than the bug
        const auto expected = call(sites[i].call, sites[i].was);
        stubs[i] = std::memcmp(sites[i].call, expected.data(), expected.size()) ? nullptr : StubTo(sites[i].call, sites[i].now);
        if (!stubs[i]) return false;
    }
    for (int i = 0; i < 4; ++i) {
        if (WriteCode(sites[i].call, call(sites[i].call, sites[i].was), call(sites[i].call, stubs[i]))) continue;
        while (i--) WriteCode(sites[i].call, call(sites[i].call, stubs[i]), call(sites[i].call, sites[i].was));
        return false;
    }
    return true;
}

}  // namespace core
