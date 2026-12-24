#pragma once
// Start folders for Meshmixer's file windows, and picking a stencil right after importing it.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <utility>

#include "names.hpp"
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
inline int g_stencilsBefore = 0;
inline std::filesystem::path g_stencilFile;
inline constexpr ULONGLONG kStencilWaitMs = 10000;
inline int StencilCount();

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

inline void* OpenFile(void* result, qt::Object* parent, const void* caption, const void* folder, const void* stockFilter, void* selected, int options) {
    const ShownFilter shown(stockFilter, selected);
    const void* filter = shown.get();
    const bool image = IsImageFilter(filter);
    if (image) g_stencilsBefore = StencilCount();
    const auto start = image ? g_folders->stencil() : g_folders->mesh();
    if (Usable(start)) { const qt::String s(start.generic_wstring()); g_openFile(result, parent, caption, s.get(), filter, selected, options); }
    else g_openFile(result, parent, caption, folder, filter, selected, options);
    const std::filesystem::path chosen = qt::String::Copy(result);
    if (!chosen.empty()) {
        if (image) { g_stencilFile = chosen; g_stencilImported = true; }
        else g_folders->SawMesh(chosen);
    }
    return result;
}
inline void* OpenFiles(void* result, qt::Object* parent, const void* caption, const void* folder, const void* stockFilter, void* selected, int options) {
    const ShownFilter shown(stockFilter, selected);
    const void* filter = shown.get();
    const bool image = IsImageFilter(filter);
    if (image) g_stencilsBefore = StencilCount();
    const auto start = image ? g_folders->stencil() : g_folders->mesh();
    if (Usable(start)) { const qt::String s(start.generic_wstring()); g_openFiles(result, parent, caption, s.get(), filter, selected, options); }
    else g_openFiles(result, parent, caption, folder, filter, selected, options);
    const auto* list = *static_cast<qt::ListData* const*>(result);  // QStringList: each item holds one QString pointer
    if (list->end > list->begin) {
        const std::filesystem::path chosen = qt::String::Copy(&list->items[list->begin]);
        if (image) { g_stencilFile = chosen; g_stencilImported = true; }
        else g_folders->SawMesh(chosen);
    }
    return result;
}
inline void* SaveFile(void* result, qt::Object* parent, const void* caption, const void* folder, const void* stockFilter, void* selected, int options) {
    const ShownFilter shown(stockFilter, selected);
    const void* filter = shown.get();
    if (Usable(g_folders->mesh())) {
        const qt::String s(Join(g_folders->mesh(), folder));
        return g_saveFile(result, parent, caption, s.get(), filter, selected, options);
    }
    return g_saveFile(result, parent, caption, folder, filter, selected, options);
}

inline bool HookFileDialogs(uint8_t* base) {
    constexpr const char* kWidgets = "Qt5Widgets.dll";
    return PatchImport(base, kWidgets, "?getOpenFileName@QFileDialog@@SA?AVQString@@PEAVQWidget@@AEBV2@11PEAV2@V?$QFlags@W4Option@QFileDialog@@@@@Z", reinterpret_cast<void*>(&OpenFile), reinterpret_cast<void**>(&g_openFile)) &&
           PatchImport(base, kWidgets, "?getOpenFileNames@QFileDialog@@SA?AVQStringList@@PEAVQWidget@@AEBVQString@@11PEAV4@V?$QFlags@W4Option@QFileDialog@@@@@Z", reinterpret_cast<void*>(&OpenFiles), reinterpret_cast<void**>(&g_openFiles)) &&
           PatchImport(base, kWidgets, "?getSaveFileName@QFileDialog@@SA?AVQString@@PEAVQWidget@@AEBV2@11PEAV2@V?$QFlags@W4Option@QFileDialog@@@@@Z", reinterpret_cast<void*>(&SaveFile), reinterpret_cast<void**>(&g_saveFile));
}

// After an import the new stencil is the first one in the list, right after the + button. A big picture
// takes a while to get there, so this waits until the list has grown.
inline int StencilCount() {
    int most = 0;
    for (qt::Object* window : qt::TopLevel())
        for (qt::Object* view : qt::Children(window, qt::g_api->listViewMeta))
            if (qt::g_api->inherits(view, "QBrushTextureLibraryListView"))
                if (const qt::Object* model = qt::g_api->viewModel(view)) most = std::max(most, qt::RowCount(model));
    return most;
}
inline const char* SelectNewStencil(ULONGLONG now) {
    static ULONGLONG since = 0;
    if (!g_stencilImported) { since = 0; return nullptr; }
    if (!since) since = now;
    const bool arrived = StencilCount() > g_stencilsBefore;
    if (!arrived && now - since < kStencilWaitMs) return nullptr;
    g_stencilImported = false;
    since = 0;
    if (!arrived) return "No new stencil came from that picture.";  // or it was for the shaders, which ask the same way
    g_folders->SawStencil(g_stencilFile);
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
    return done ? "Picked the imported stencil." : "Could not find the stencil list.";
}

}  // namespace core
