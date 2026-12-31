#pragma once
// The Meshmixer icon pinned to the taskbar is a shortcut that starts Meshmixer on its own. These functions
// find it, and make it start this program instead or put it back.
#include <windows.h>
#include <propsys.h>
#include <shlobj.h>

#include <filesystem>
#include <string>
#include <vector>

namespace pin {

namespace fs = std::filesystem;

inline constexpr wchar_t kIdentity[] = L"Meshmixtended";  // same as the window's, see core/taskbar.hpp
inline constexpr PROPERTYKEY kIdentityKey = {{0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};

struct Shortcut { fs::path file, target; };

inline bool SameFile(const fs::path& a, const fs::path& b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; }

class Link {
public:
    explicit Link(const fs::path& file) {
        if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link_))) ||
            FAILED(link_->QueryInterface(IID_PPV_ARGS(&disk_)))) return;
        open_ = SUCCEEDED(disk_->Load(file.c_str(), STGM_READWRITE));
    }
    ~Link() { if (disk_) disk_->Release(); if (link_) link_->Release(); }
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;

    fs::path Target() {
        wchar_t path[MAX_PATH] = L"";
        return open_ && link_->GetPath(path, MAX_PATH, nullptr, 0) == S_OK ? fs::path(path) : fs::path();
    }
    bool Point(const fs::path& program, const std::wstring& iconFile, const wchar_t* identity) {
        if (!open_ || FAILED(link_->SetPath(program.c_str())) || FAILED(link_->SetArguments(L"")) ||
            FAILED(link_->SetWorkingDirectory(program.parent_path().c_str())) || FAILED(link_->SetIconLocation(iconFile.c_str(), 0))) return false;
        IPropertyStore* store = nullptr;
        if (FAILED(link_->QueryInterface(IID_PPV_ARGS(&store)))) return false;
        PROPVARIANT value{};  // empty takes the identity off
        if (identity) { value.vt = VT_LPWSTR; value.pwszVal = const_cast<wchar_t*>(identity); }
        const bool set = SUCCEEDED(store->SetValue(kIdentityKey, value)) && SUCCEEDED(store->Commit());
        store->Release();
        return set && SUCCEEDED(disk_->Save(nullptr, TRUE));
    }

private:
    IShellLinkW* link_ = nullptr;
    IPersistFile* disk_ = nullptr;
    bool open_ = false;
};

inline std::vector<Shortcut> Pinned(const fs::path& appData) {
    std::vector<Shortcut> found;
    std::error_code ec;
    const fs::path folder = appData / L"Microsoft" / L"Internet Explorer" / L"Quick Launch" / L"User Pinned" / L"TaskBar";
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (_wcsicmp(it->path().extension().c_str(), L".lnk") != 0) continue;
        found.push_back({it->path(), Link(it->path()).Target()});
    }
    return found;
}
inline bool Point(const Shortcut& shortcut, const fs::path& program, const std::wstring& iconFile, const wchar_t* identity) {
    if (!Link(shortcut.file).Point(program, iconFile, identity)) return false;
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, shortcut.file.c_str(), nullptr);
    return true;
}

}  // namespace pin
