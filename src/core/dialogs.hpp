#pragma once
// Start folders for Meshmixer's file windows, and picking a stencil right after importing it.
#include <filesystem>
#include <fstream>
#include <mutex>
#include <utility>

#include "patch.hpp"
#include "qt.hpp"

namespace core {

class Folders {
public:
    explicit Folders(std::filesystem::path file) : file_(std::move(file)) {
        std::ifstream in(file_);
        for (std::string line; std::getline(in, line);) {
            const std::u8string text(line.begin(), line.end());
            if (line.starts_with("stencil=")) stencil_ = std::filesystem::path(text.substr(8));
        }
    }
    void SawMesh(const std::filesystem::path& file) {  // a mesh or scene the user opened
        const auto folder = file.parent_path();
        if (folder.empty() || !file.is_absolute()) return;
        std::lock_guard lock(mutex_);
        mesh_ = folder;
    }
    std::filesystem::path mesh() { std::lock_guard lock(mutex_); return mesh_; }
    std::filesystem::path stencil() { return stencil_; }
    void SawStencil(const std::filesystem::path& file) {
        stencil_ = file.parent_path();
        const std::u8string text = stencil_.u8string();
        std::ofstream(file_, std::ios::trunc) << "stencil=" << std::string(text.begin(), text.end()) << '\n';
    }
private:
    std::filesystem::path file_, mesh_, stencil_;
    std::mutex mutex_;  // meshes may be read off the GUI thread
};
inline Folders* g_folders = nullptr;
inline bool g_stencilImported = false;

using FileDialog = void* (*)(void* result, qt::Object* parent, const void* caption, const void* folder, const void* filter, void* selected, int options);
inline FileDialog g_openFile = nullptr, g_openFiles = nullptr, g_saveFile = nullptr;

inline bool IsImageFilter(const void* filter) {
    std::wstring f = qt::String::Copy(filter);
    CharLowerW(f.data());
    return f.find(L"png") != std::wstring::npos && f.find(L"stl") == std::wstring::npos && f.find(L"obj") == std::wstring::npos;
}
inline std::wstring Join(const std::filesystem::path& folder, const void* given) {  // keep a suggested file name
    const std::filesystem::path path = qt::String::Copy(given);
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec)) return folder.generic_wstring();  // Meshmixer passes the last folder
    return (folder / path.filename()).generic_wstring();
}
inline bool Usable(const std::filesystem::path& folder) { std::error_code ec; return !folder.empty() && std::filesystem::is_directory(folder, ec); }

inline void* OpenFile(void* result, qt::Object* parent, const void* caption, const void* folder, const void* filter, void* selected, int options) {
    const bool image = IsImageFilter(filter);
    const auto start = image ? g_folders->stencil() : g_folders->mesh();
    if (Usable(start)) { const qt::String s(start.generic_wstring()); g_openFile(result, parent, caption, s.get(), filter, selected, options); }
    else g_openFile(result, parent, caption, folder, filter, selected, options);
    const std::filesystem::path chosen = qt::String::Copy(result);
    if (!chosen.empty()) {
        if (image) { g_folders->SawStencil(chosen); g_stencilImported = true; }
        else g_folders->SawMesh(chosen);
    }
    return result;
}
inline void* OpenFiles(void* result, qt::Object* parent, const void* caption, const void* folder, const void* filter, void* selected, int options) {
    const bool image = IsImageFilter(filter);
    const auto start = image ? g_folders->stencil() : g_folders->mesh();
    if (Usable(start)) { const qt::String s(start.generic_wstring()); g_openFiles(result, parent, caption, s.get(), filter, selected, options); }
    else g_openFiles(result, parent, caption, folder, filter, selected, options);
    const auto* list = *static_cast<qt::ListData* const*>(result);  // QStringList: each item holds one QString pointer
    if (list->end > list->begin) {
        const std::filesystem::path chosen = qt::String::Copy(&list->items[list->begin]);
        if (image) { g_folders->SawStencil(chosen); g_stencilImported = true; }
        else g_folders->SawMesh(chosen);
    }
    return result;
}
inline void* SaveFile(void* result, qt::Object* parent, const void* caption, const void* folder, const void* filter, void* selected, int options) {
    if (Usable(g_folders->mesh())) {
        const qt::String s(Join(g_folders->mesh(), folder));
        return g_saveFile(result, parent, caption, s.get(), filter, selected, options);
    }
    return g_saveFile(result, parent, caption, folder, filter, selected, options);
}

inline bool PatchImport(uint8_t* base, const char* dll, const char* name, void* to, void** old) {
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; d->Name; ++d) {
        if (_stricmp(reinterpret_cast<const char*>(base + d->Name), dll)) continue;
        const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
        auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) || std::strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name, name)) continue;
            DWORD protect = 0;
            if (!VirtualProtect(&slots->u1.Function, sizeof(void*), PAGE_READWRITE, &protect)) return false;
            *old = reinterpret_cast<void*>(slots->u1.Function);
            slots->u1.Function = reinterpret_cast<ULONGLONG>(to);
            VirtualProtect(&slots->u1.Function, sizeof(void*), protect, &protect);
            return true;
        }
    }
    return false;
}
inline bool HookFileDialogs(uint8_t* base) {
    constexpr const char* kWidgets = "Qt5Widgets.dll";
    return PatchImport(base, kWidgets, "?getOpenFileName@QFileDialog@@SA?AVQString@@PEAVQWidget@@AEBV2@11PEAV2@V?$QFlags@W4Option@QFileDialog@@@@@Z", reinterpret_cast<void*>(&OpenFile), reinterpret_cast<void**>(&g_openFile)) &&
           PatchImport(base, kWidgets, "?getOpenFileNames@QFileDialog@@SA?AVQStringList@@PEAVQWidget@@AEBVQString@@11PEAV4@V?$QFlags@W4Option@QFileDialog@@@@@Z", reinterpret_cast<void*>(&OpenFiles), reinterpret_cast<void**>(&g_openFiles)) &&
           PatchImport(base, kWidgets, "?getSaveFileName@QFileDialog@@SA?AVQString@@PEAVQWidget@@AEBV2@11PEAV2@V?$QFlags@W4Option@QFileDialog@@@@@Z", reinterpret_cast<void*>(&SaveFile), reinterpret_cast<void**>(&g_saveFile));
}

// After an import the new stencil is the first one in the list, right after the + button.
inline bool SelectNewStencil() {
    if (!g_stencilImported) return false;
    g_stencilImported = false;
    bool done = false;
    for (qt::Object* window : qt::TopLevel())
        for (qt::Object* view : qt::Children(window, qt::g_api->listViewMeta)) {
            if (!qt::g_api->inherits(view, "QBrushTextureLibraryListView")) continue;
            const qt::Object* model = qt::g_api->viewModel(view);
            const int rows = model ? qt::RowCount(model) : 0;
            if (rows < 2) continue;
            const qt::ModelIndex newest = qt::Index(model, 1);
            // Meshmixer takes a stencil only while the left button is down, as when it is clicked.
            const int buttons = std::exchange(*qt::g_api->mouseButtons, 1);
            qt::g_api->viewSetCurrent(view, &newest);
            *qt::g_api->mouseButtons = buttons;
            done = true;
        }
    return done;
}

}  // namespace core
