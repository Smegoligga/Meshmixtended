#pragma once
// Two things that made the Surface brush, the one with stencils, slow on a dense scan.
#include <cstring>

#include "patch.hpp"

namespace core {

// SurfaceBrushTool lays the stencil out over the surface (RVA 0x5191E0) for every frame, pressed or
// not, and then draws the scan around the cursor triangle by triangle. With no button down nothing uses
// that: the brush circle comes from the point under the cursor. So it only happens while painting, and
// an empty layout makes the tool draw the scan the normal, fast way.
using LayStencil = void(__fastcall*)(uint8_t* tool, uint8_t* brush, void* frame, unsigned triangle, float radius);
inline LayStencil g_layStencil = nullptr;

inline void Empty(uint8_t* vector) { std::memcpy(vector + 8, vector, 8); }  // std::vector: end = begin

inline void __fastcall LayStencilWhilePainting(uint8_t* tool, uint8_t* brush, void* frame, unsigned triangle, float radius) {
    constexpr size_t kPainting = 0x624, kVertices = 0x80, kCoordinates = 0x98;
    if (tool[kPainting]) return g_layStencil(tool, brush, frame, triangle, radius);
    Empty(brush + kVertices);
    Empty(brush + kCoordinates);
}

inline uint8_t* StubTo(uint8_t* site, const void* function) {  // jmp [function]
    uint8_t* stub = AllocateNear(site, 0x1000);
    if (!stub) return nullptr;
    const uint8_t jump[6] = {0xFF, 0x25, 0, 0, 0, 0};
    std::memcpy(stub, jump, 6);
    std::memcpy(stub + 6, &function, 8);
    DWORD old = 0;
    if (!VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &old)) return nullptr;
    FlushInstructionCache(GetCurrentProcess(), stub, 14);
    return stub;
}

inline bool PatchIdleStencil(uint8_t* base) {
    uint8_t* site = base + 0x515E3B;  // call 0x5191E0
    g_layStencil = reinterpret_cast<LayStencil>(base + 0x5191E0);
    uint8_t* stub = StubTo(site, reinterpret_cast<const void*>(&LayStencilWhilePainting));
    return stub && WriteCode(site, Assembler(site).jump({0xE8}, base + 0x5191E0).code(), Assembler(site).jump({0xE8}, stub).code());
}

// std::vector<unsigned> grows 1, 2, 3, 4, 6: five allocations for the six neighbours of one point, and
// the brushes ask for the neighbours of every point under them. Starting at 8 makes that one.
inline bool PatchSmallLists(uint8_t* base) {
    uint8_t* site = base + 0x1BA488;  // the growth function's last step: jmp 0x1BA370, new capacity in rdx
    uint8_t* allocate = base + 0x1BA370;
    uint8_t* stub = AllocateNear(site, 0x1000);
    if (!stub) return false;
    Assembler a(stub);
    a.bytes({0x48, 0x83, 0xFA, 0x08, 0x73, 0x05, 0xBA, 0x08, 0, 0, 0}).jump({0xE9}, allocate);  // cmp rdx, 8; jae +5; mov edx, 8
    std::memcpy(stub, a.code().data(), a.code().size());
    DWORD old = 0;
    if (!VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &old)) return false;
    FlushInstructionCache(GetCurrentProcess(), stub, a.code().size());
    return WriteCode(site, Assembler(site).jump({0xE9}, allocate).code(), Assembler(site).jump({0xE9}, stub).code());
}

}  // namespace core
