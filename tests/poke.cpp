// poke menu <id> | poke key <vk> | poke wait
#include <windows.h>
#include <cstdlib>
#include <cstring>
int main(int c, char** v) {
    HWND h = nullptr; for (int i = 0; i < 100 && !(h = FindWindowA("MeshmixtendedWindow", nullptr)); ++i) Sleep(100);
    if (c > 2 && !strcmp(v[1], "menu")) return h && PostMessageA(h, WM_COMMAND, atoi(v[2]), 0) ? 0 : 1;
    if (c > 2 && !strcmp(v[1], "key")) { HWND f = FindWindowA("fake", nullptr); SetForegroundWindow(f); Sleep(400); BYTE k = (BYTE)atoi(v[2]); keybd_event(k, 0, 0, 0); Sleep(50); keybd_event(k, 0, KEYEVENTF_KEYUP, 0); return 0; }
    return h ? 0 : 1;
}
