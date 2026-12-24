#pragma once
// Writes where a crash happened to crash.txt, so it can be found and fixed. Addresses only: no file
// names, nothing from the scene.
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

namespace core {

inline std::filesystem::path g_crashFile;

inline void WriteCrash(const char* what, CONTEXT c) {
    static std::atomic<bool> written = false;
    if (written.exchange(true)) return;
    std::string text = std::string("Meshmixtended crash: ") + what + "\r\n";
    for (int i = 0; i < 24 && (c.Rip || i == 0); ++i) {
        HMODULE module = nullptr;
        char path[MAX_PATH] = "?", line[MAX_PATH + 32];
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(c.Rip), &module);
        if (module) GetModuleFileNameA(module, path, MAX_PATH);
        const char* name = std::strrchr(path, '\\');
        std::snprintf(line, sizeof line, "%s+%llX\r\n", name ? name + 1 : path, static_cast<unsigned long long>(c.Rip - reinterpret_cast<DWORD64>(module)));
        text += line;
        DWORD64 base = 0, frame = 0;
        void* data = nullptr;
        if (auto* entry = RtlLookupFunctionEntry(c.Rip, &base, nullptr)) RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, entry, &c, &data, &frame, nullptr);
        else if (i == 0 && !module) { c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp); c.Rsp += 8; }  // called an address that is no code
        else break;
    }
    const HANDLE file = CreateFileW(g_crashFile.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD done = 0;
    WriteFile(file, text.data(), DWORD(text.size()), &done, nullptr);
    CloseHandle(file);
}

inline LPTOP_LEVEL_EXCEPTION_FILTER g_stockFilter = nullptr;
inline LONG WINAPI OnUnhandled(EXCEPTION_POINTERS* e) {
    char what[32];
    std::snprintf(what, sizeof what, "%08lX", e->ExceptionRecord->ExceptionCode);
    WriteCrash(what, *e->ContextRecord);
    return g_stockFilter ? g_stockFilter(e) : EXCEPTION_CONTINUE_SEARCH;
}
inline void OnAbort(int) {
    CONTEXT here;
    RtlCaptureContext(&here);
    WriteCrash("abort", here);
}

inline void WatchForCrashes(std::filesystem::path file) {
    g_crashFile = std::move(file);
    DeleteFileW(g_crashFile.c_str());
    // Meshmixer turns kernel32's own SetUnhandledExceptionFilter into a no-op once it has set its filter.
    using SetFilter = LPTOP_LEVEL_EXCEPTION_FILTER(WINAPI*)(LPTOP_LEVEL_EXCEPTION_FILTER);
    if (const auto set = reinterpret_cast<SetFilter>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "SetUnhandledExceptionFilter")))) g_stockFilter = set(OnUnhandled);
    // Meshmixer's own C runtime, not the one this DLL carries.
    using Signal = void* (*)(int, void (*)(int));
    if (const HMODULE crt = GetModuleHandleW(L"ucrtbase.dll"))
        if (const auto set = reinterpret_cast<Signal>(reinterpret_cast<void*>(GetProcAddress(crt, "signal")))) set(22, OnAbort);  // SIGABRT
}

}  // namespace core
