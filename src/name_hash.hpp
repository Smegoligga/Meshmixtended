#pragma once
#include <cstdint>
#include <string_view>

namespace mm {

// Names an action in a window message, which only carries a number. Shared by the program and the DLL.
constexpr uint32_t NameHash(std::string_view name) {
    uint32_t h = 2166136261u;
    for (const char c : name) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    return h;
}

}  // namespace mm
