#include "dialogs.hpp"
#include "keybinds.hpp"
#include "patch.hpp"
#include "progress.hpp"
#include "stl_hook.hpp"

#include <shlobj.h>

namespace fs = std::filesystem;

namespace {

constexpr DWORD kTickMs = 150;
constexpr UINT kFirstAction = 100;  // the launcher's menu ids for [Actions]

HMODULE g_self = nullptr;
fs::path g_dataDir;
core::Keybinds* g_keybinds = nullptr;
HHOOK g_hook = nullptr;

void Log(const std::string& text) { std::ofstream(g_dataDir / L"log.txt", std::ios::app) << "[inside Meshmixer] " << text << '\n'; }

bool KnownBuild(const uint8_t* base) {
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return nt->OptionalHeader.SizeOfImage == core::kImageSize;
}

std::vector<std::pair<std::string, std::string>> ReadModActions() {
    std::vector<std::pair<std::string, std::string>> out;
    std::ifstream in(g_dataDir / L"Meshmixtended.ini");
    bool inside = false;
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == ';') continue;
        if (line[0] == '[') { inside = line == "[Actions]"; continue; }
        const size_t eq = line.find('='), bar = line.find('|');
        if (!inside || eq == std::string::npos || bar == std::string::npos || bar < eq) continue;
        std::string name = line.substr(eq + 1, bar - eq - 1);
        name.erase(0, name.find_first_not_of(' '));
        name.erase(name.find_last_not_of(' ') + 1);
        out.emplace_back(line.substr(0, eq), name);
    }
    return out;
}
void RunModAction(int index) {
    if (const HWND launcher = FindWindowW(L"MeshmixtendedWindow", nullptr)) PostMessageW(launcher, WM_COMMAND, kFirstAction + UINT(index), 0);
}

// After a long calculation Meshmixer often leaves its panels undrawn until the mouse passes over them.
// Any pause of the GUI thread is followed by two full redraws, the second after its fade-in.
void RedrawAfterPause(ULONGLONG now) {
    static ULONGLONG last = now, first = 0, second = 0;
    if (now - last > 400) { first = now + 60; second = now + 700; }
    last = now;
    if (!first && !second) return;
    if (now < (first ? first : second)) return;
    if (first) first = 0;
    else second = 0;
    for (qt::Object* window : qt::TopLevel()) {
        if (!qt::g_api->isVisible(window)) continue;
        qt::g_api->update(window);
        for (qt::Object* child : qt::Children(window, qt::g_api->widgetMeta)) if (qt::g_api->isVisible(child)) qt::g_api->update(child);
    }
}

LRESULT CALLBACK OnMessage(int code, WPARAM removed, LPARAM lParam) {
    if (code == HC_ACTION && removed == PM_REMOVE && g_keybinds) {
        static ULONGLONG next = 0;
        static bool inside = false;
        auto& msg = *reinterpret_cast<MSG*>(lParam);
        if (!core::CancelInsteadOfClose(msg)) g_keybinds->Filter(msg);
        if (const ULONGLONG now = GetTickCount64(); !inside && now >= next) {
            inside = true;
            next = now + kTickMs;
            g_keybinds->OfferTab();
            RedrawAfterPause(now);
            if (core::g_stencilImported) Log(core::SelectNewStencil() ? "Picked the imported stencil." : "Could not find the stencil list.");
            inside = false;
        }
    }
    return CallNextHookEx(g_hook, code, removed, lParam);
}

struct MainWindow { HWND hwnd; DWORD thread; };
BOOL CALLBACK FindMain(HWND hwnd, LPARAM out) {
    DWORD pid = 0;
    const DWORD thread = GetWindowThreadProcessId(hwnd, &pid);
    wchar_t title[64] = L"";
    if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd) || !GetWindowTextW(hwnd, title, 64) || wcsncmp(title, L"Autodesk Meshmixer", 18) || wcsstr(title, L"EULA")) return TRUE;
    *reinterpret_cast<MainWindow*>(out) = {hwnd, thread};
    return FALSE;
}
// Runs once on the GUI thread, before the message hook goes live.
LRESULT CALLBACK Prepare(int code, WPARAM wParam, LPARAM lParam) {
    static bool done = false;
    if (code == HC_ACTION && !done) {
        done = true;
        qt::Object* main = nullptr;
        for (qt::Object* w : qt::TopLevel()) if (qt::g_api->inherits(w, "QMainWindow")) main = w;
        auto* keybinds = new core::Keybinds(g_dataDir / L"keybinds.txt", RunModAction, Log);
        keybinds->SetModActions(ReadModActions());
        if (main) keybinds->AddMenuActions(main);
        keybinds->Load();
        g_keybinds = keybinds;
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

}  // namespace

// Called on its own thread by the launcher once the DLL is loaded.
extern "C" __declspec(dllexport) DWORD WINAPI Start(void*) {
    PWSTR raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &raw))) return 1;
    g_dataDir = fs::path(raw) / L"Meshmixtended";
    CoTaskMemFree(raw);
    uint8_t* base = core::Base();
    if (!KnownBuild(base)) { Log("This is a different Meshmixer build, so nothing inside it was changed."); return 1; }
    Log(core::PatchMakeSolidFill(base) ? "Make Solid crash fix on." : "Make Solid crash fix NOT applied.");
    Log(core::HookStlImport(base, Log) ? "Fast STL import on." : "Fast STL import NOT applied.");
    if (!qt::Load()) { Log("Qt functions missing: keybinds, folders and stencils left off."); return 1; }
    core::g_folders = new core::Folders(g_dataDir / L"folders.txt");
    int count = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; args && i < count; ++i) core::g_folders->SawMesh(args[i]);
    LocalFree(args);
    core::g_sawMesh = [](const wchar_t* path) { core::g_folders->SawMesh(path); };
    Log(core::HookFileDialogs(base) ? "File windows open in your last folder." : "File windows NOT changed.");
    MainWindow window{};
    for (int i = 0; i < 600 && !window.hwnd; ++i) { EnumWindows(FindMain, reinterpret_cast<LPARAM>(&window)); if (!window.hwnd) Sleep(100); }
    if (!window.hwnd) { Log("Meshmixer's window never appeared."); return 1; }
    const HHOOK prepare = SetWindowsHookExW(WH_GETMESSAGE, Prepare, g_self, window.thread);
    for (int i = 0; i < 100 && !g_keybinds; ++i) { PostThreadMessageW(window.thread, WM_NULL, 0, 0); Sleep(50); }
    UnhookWindowsHookEx(prepare);
    g_hook = SetWindowsHookExW(WH_GETMESSAGE, OnMessage, g_self, window.thread);
    Log(g_keybinds && g_hook ? "Keybinds on." : "Keybinds NOT started.");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) { g_self = self; DisableThreadLibraryCalls(self); }
    return TRUE;
}
