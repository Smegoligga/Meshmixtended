#pragma once
// Bridge and Handle need two selected areas. With anything else Meshmixer only says that an unknown fatal
// error has occurred. Here the two get codes of their own, and the message says what to select.
#include <string>

#include "brush.hpp"
#include "qt.hpp"

namespace core {

enum : unsigned { kBridgeSelection = 0x1064, kHandleSelection = 0x1065 };

inline void SetText(void* string, const std::wstring& text) {
    qt::g_api->stringFree(string);
    qt::g_api->stringNew(string, text.c_str(), int(text.size()));
}

inline void __fastcall ToolErrorText(void*, unsigned code, void* title, void* text) {  // RVA 0x228050, which ignored the code
    SetText(title, L"Error");
    if (code == kBridgeSelection) SetText(text, L"Bridge joins two open edges of the scan. Select a few triangles along each of the two, then start it again.");
    else if (code == kHandleSelection) SetText(text, L"Handle connects two areas. Select exactly two separate areas, then start it again.");
    else SetText(text, L"An unknown fatal error has occurred in the current Tool. Aborting.");
}

inline bool ExplainSelections(uint8_t* base) {
    uint8_t* const text = base + 0x228050;
    uint8_t* stub = StubTo(text, reinterpret_cast<const void*>(&ToolErrorText));
    const auto code = [](unsigned value) { return std::vector<uint8_t>{0xBA, uint8_t(value), uint8_t(value >> 8), 0, 0}; };  // mov edx, value
    return stub && WriteCode(text, {0x48, 0x89, 0x5C, 0x24, 0x08}, Assembler(text).jump({0xE9}, stub).code()) &&
           WriteCode(base + 0x9512C1, code(0x64), code(kBridgeSelection)) && WriteCode(base + 0x97A451, code(0x64), code(kHandleSelection));
}

}  // namespace core
