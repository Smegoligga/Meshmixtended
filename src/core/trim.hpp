#pragma once
// A big Make Solid or a long session leaves the program holding on to memory it no longer uses.
// It goes back to Windows when you switch to another program.
#include <windows.h>

namespace core {

inline void ReturnUnusedMemory() {
    struct { DWORD version, flags; } optimize{1, 0};
    HeapSetInformation(nullptr, static_cast<HEAP_INFORMATION_CLASS>(3), &optimize, sizeof optimize);  // HeapOptimizeResources, Windows 8.1 and later
    HeapCompact(GetProcessHeap(), 0);  // the one malloc and new use; others may not be safe to touch from here
}

inline DWORD WINAPI TrimWhenAway(void*) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    constexpr ULONGLONG kAtMostEveryMs = 60000;
    ULONGLONG last = 0;
    for (bool was = true;; Sleep(2000)) {
        DWORD process = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &process);
        const bool here = process == GetCurrentProcessId();
        if (was && !here && GetTickCount64() - last > kAtMostEveryMs) {
            ReturnUnusedMemory();
            last = GetTickCount64();
        }
        was = here;
    }
}

inline void StartTrimming() {
    if (const HANDLE thread = CreateThread(nullptr, 0, TrimWhenAway, nullptr, 0, nullptr)) CloseHandle(thread);
}

}  // namespace core
