#include "src/pin.hpp"
#include <cstdio>
int wmain(int, wchar_t** v) {
    CoInitialize(nullptr);
    const pin::fs::path appData = v[1], stock = L"C:\\Windows\\System32\\notepad.exe", ours = L"C:\\Windows\\System32\\write.exe";
    const auto folder = appData / L"Microsoft" / L"Internet Explorer" / L"Quick Launch" / L"User Pinned" / L"TaskBar";
    pin::fs::create_directories(folder);
    const auto file = folder / L"Meshmixer.lnk";
    IShellLinkW* link; IPersistFile* disk;
    CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)); link->SetPath(stock.c_str());
    link->QueryInterface(IID_PPV_ARGS(&disk)); disk->Save(file.c_str(), TRUE);
    const auto show = [&] {
        for (const auto& s : pin::Pinned(appData)) wprintf(L"target %ls\n", s.target.c_str());
        IShellLinkW* l; IPersistFile* d; IPropertyStore* store; PROPVARIANT value{}; wchar_t icon[260] = L""; int index = 0;
        CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&l)); l->QueryInterface(IID_PPV_ARGS(&d)); d->Load(file.c_str(), 0);
        l->QueryInterface(IID_PPV_ARGS(&store)); store->GetValue(pin::kIdentityKey, &value); l->GetIconLocation(icon, 260, &index);
        wprintf(L"identity %d %ls icon %ls,%d\n", value.vt, value.vt == VT_LPWSTR ? value.pwszVal : L"-", icon, index);
    };
    show();
    wprintf(L"point %d\n", pin::Point(pin::Pinned(appData)[0], ours, stock.wstring(), pin::kIdentity)); show();
    wprintf(L"back %d\n", pin::Point(pin::Pinned(appData)[0], stock, stock.wstring(), nullptr)); show();
    fflush(stdout);
    return 0;
}
