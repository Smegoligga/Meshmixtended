#pragma once
// Make Solid, Hollow and a few others fill a box of cells, one number each, and get its size from the
// function at RVA 0x741D00. With no scan active they measure memory that was never filled in, ask for an
// absurd amount, nothing catches the failure, and Meshmixer is gone. Such a box is turned into "nothing
// to do" here. A real scan is only touched when it can't fit in the memory there is: then the accuracy
// is lowered until it does.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "patch.hpp"

namespace core {

// Cells that fit: measured at accuracy 512, each needs 24 bytes or more until the mesh is done. The
// program multiplies in 32 bits, which is the other limit.
inline uint64_t MaxCells(uint64_t freeBytes) { return std::clamp<uint64_t>(freeBytes / 24, 1u << 20, 0x7FFFFFFFu); }

inline bool Fits(const int (&size)[3], uint64_t maxCells) {
    if (size[0] <= 0 || size[1] <= 0 || size[2] <= 0) return false;
    const uint64_t face = uint64_t(size[0]) * uint64_t(size[1]);
    return face <= maxCells && face * uint64_t(size[2]) <= maxCells;
}

inline bool RealBox(const float* box) {  // min x, y, z, max x, y, z
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(box[i]) || !std::isfinite(box[i + 3]) || std::fabs(box[i]) > 1e6f || std::fabs(box[i + 3]) > 1e6f || box[i] > box[i + 3]) return false;
    return true;
}

using GridSize = void (*)(void* mesh, const float* box, unsigned accuracy, float* cell, float* origin, int* size, int border);
inline GridSize g_gridSize = nullptr;
inline void (*g_onLowered)(unsigned from, unsigned to) = nullptr;

inline void GuardedGridSize(void* mesh, const float* box, unsigned accuracy, float* cell, float* origin, int* size, int border) {
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof memory;
    const uint64_t most = GlobalMemoryStatusEx(&memory) ? MaxCells(memory.ullAvailPageFile) : 0x7FFFFFFFu;
    const auto& cells = reinterpret_cast<const int(&)[3]>(*size);
    g_gridSize(mesh, box, accuracy, cell, origin, size, border);
    if (*cell == 0 || Fits(cells, most)) return;
    unsigned use = accuracy;
    if (RealBox(box))
        while (!Fits(cells, most) && use > 16) {
            use = use * 19 / 20;
            g_gridSize(mesh, box, use, cell, origin, size, border);
        }
    if (!Fits(cells, most)) {
        *cell = 0;  // Meshmixer's own sign for nothing to do
        size[0] = size[1] = size[2] = 0;
    } else if (g_onLowered) g_onLowered(accuracy, use);
}

inline bool GuardGridMemory(uint8_t* base, void (*onLowered)(unsigned, unsigned)) {
    g_onLowered = onLowered;
    uint8_t* site = base + 0x741D00;
    const std::vector<uint8_t> first = {0x48, 0x89, 0x5C, 0x24, 0x08};  // mov [rsp+8], rbx
    uint8_t* stub = AllocateNear(site, 0x1000);
    if (!stub) return false;
    Assembler original(stub);
    original.bytes({0x48, 0x89, 0x5C, 0x24, 0x08}).jump({0xE9}, site + first.size());
    std::memcpy(stub, original.code().data(), original.code().size());
    uint8_t* detour = stub + 32;  // jmp [rip+0]; address
    const uint8_t farJump[] = {0xFF, 0x25, 0, 0, 0, 0};
    std::memcpy(detour, farJump, sizeof farJump);
    const void* to = reinterpret_cast<const void*>(&GuardedGridSize);
    std::memcpy(detour + sizeof farJump, &to, sizeof to);
    DWORD old = 0;
    if (!VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &old)) return false;
    FlushInstructionCache(GetCurrentProcess(), stub, 64);
    g_gridSize = reinterpret_cast<GridSize>(reinterpret_cast<void*>(stub));
    return WriteCode(site, first, Assembler(site).jump({0xE9}, detour).code());
}

}  // namespace core
