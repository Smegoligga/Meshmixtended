#pragma once
// Escape in Meshmixer's "Please Wait" window closes it at once and frees what the working thread still
// uses, which can crash. Its Cancel button tells the thread to stop and waits, so Escape and closing the
// window press that button instead.
#include <windows.h>

#include "qt.hpp"

namespace core {

inline bool ClosesWindow(const MSG& msg) {
    switch (msg.message) {
        case WM_KEYDOWN: return msg.wParam == VK_ESCAPE;
        case WM_SYSKEYDOWN: return msg.wParam == VK_F4;
        case WM_NCLBUTTONDOWN: return msg.wParam == HTCLOSE;
        case WM_SYSCOMMAND: return (msg.wParam & 0xFFF0) == SC_CLOSE;
        case WM_CLOSE: return true;
        default: return false;
    }
}

// True when the message was for the progress window and has been dealt with.
inline bool CancelInsteadOfClose(MSG& msg) {
    if (!ClosesWindow(msg)) return false;
    qt::Object* dialog = qt::g_api->activeModalWidget();
    if (!dialog || !qt::g_api->inherits(dialog, "QThreadedProgressMonitor")) return false;
    msg.message = WM_NULL;
    msg.wParam = msg.lParam = 0;
    for (qt::Object* button : qt::Children(dialog, qt::g_api->pushButtonMeta)) qt::g_api->buttonClick(button);
    return true;
}

}  // namespace core
