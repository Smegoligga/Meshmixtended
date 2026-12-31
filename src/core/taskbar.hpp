#pragma once
// The window's icon, and what the taskbar does with it: pinning the window pins Meshmixtended, not the
// Meshmixer inside it.
#include <windows.h>
#include <propsys.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <filesystem>
#include <string>

#include "qt.hpp"

namespace core {

inline void SetIcon(HMODULE self) {
    const HRSRC found = FindResourceW(self, MAKEINTRESOURCEW(1), reinterpret_cast<LPCWSTR>(RT_RCDATA));
    const HGLOBAL loaded = found ? LoadResource(self, found) : nullptr;
    if (!loaded) return;
    alignas(16) static unsigned char pixmap[64], icon[16];  // Qt's own copies live as long as Meshmixer
    qt::g_api->pixmapNew(pixmap);
    if (!qt::g_api->pixmapLoad(pixmap, LockResource(loaded), SizeofResource(self, found), "PNG", 0)) return;
    qt::g_api->iconNew(icon, pixmap);
    qt::g_api->setAppIcon(icon);
    for (qt::Object* window : qt::TopLevel()) qt::g_api->setWidgetIcon(window, icon);
}

inline bool SetTaskbarIdentity(HWND window, const std::filesystem::path& program, const std::filesystem::path& icon) {
    constexpr GUID kAppModel = {0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}};
    IPropertyStore* store = nullptr;
    if (FAILED(SHGetPropertyStoreForWindow(window, IID_PPV_ARGS(&store)))) return false;
    bool ok = true;
    const auto set = [&](DWORD id, const std::wstring& text) {
        PROPVARIANT value{};
        value.vt = VT_LPWSTR;
        value.pwszVal = const_cast<wchar_t*>(text.c_str());
        ok &= SUCCEEDED(store->SetValue(PROPERTYKEY{kAppModel, id}, value));
    };
    set(2, L"\"" + program.wstring() + L"\"");  // relaunch command
    set(3, icon.wstring() + L",0");          // relaunch icon
    set(4, L"Meshmixtended");                   // relaunch name
    set(5, L"Meshmixtended");                   // identity, last: it makes the others count
    store->Release();
    return ok;
}

}  // namespace core
