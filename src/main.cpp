#include "remote.hpp"

#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

#include "default_config.hpp"
#include "macro.hpp"
#include "name_hash.hpp"
#include "pin.hpp"
#include "tools.hpp"

namespace fs = std::filesystem;

namespace {

constexpr wchar_t kClass[] = L"MeshmixtendedWindow";
constexpr wchar_t kTitle[] = L"Meshmixtended";
constexpr UINT kTrayMessage = WM_APP + 1, kNotifyMessage = WM_APP + 2, kNamedAction = WM_APP + 3, kAccuracyLowered = WM_APP + 4;
constexpr UINT kPollMs = 250;
constexpr int kMaxMaximiseAttempts = 20, kStablePolls = 4;
constexpr DWORD kCommandTimeoutMs = 5000, kPollTimeoutMs = 8000, kPollEveryMs = 250, kPollRetryMs = 1000, kGeometryTimeoutMs = 60000, kFileTimeoutMs = 180000;
enum MenuId : UINT { kSettings = 1, kReload, kSnapshots, kTest, kLog, kPin, kQuit, kFirstAction = 100 };

struct Setting { std::string key, value; };
struct Config {
    std::wstring meshmixerPath;
    bool maximise = true;
    bool meshmixerIcon = true;
    std::vector<Setting> meshmixerIni;
    std::map<std::string, std::map<std::string, mm::ToolValue>> toolDefaults;
    bool rememberTools = true;
    std::vector<mm::Action> actions;
};
struct MaximiseState { int attempts = 0, stable = 0; bool done = false; };
struct Tracked { DWORD pid; HANDLE process; };

HWND g_window = nullptr;
fs::path g_dataDir, g_configPath, g_rememberedPath, g_logPath, g_snapshotDir;
Config g_config;
std::vector<Tracked> g_tracked;
std::map<HWND, MaximiseState> g_windows;
std::atomic<bool> g_busy = false;
DWORD g_lastPid = 0;  // main thread: the window last in front
std::map<DWORD, uint16_t> g_ports;  // control port of each window we started
std::mutex g_portsMutex;
std::atomic<DWORD> g_frontPid = 0;  // Meshmixer whose main window is in front, else 0
int g_modal = 0;
std::thread g_worker;
std::mutex g_workMutex;
std::condition_variable g_workReady;
std::deque<std::function<void()>> g_jobs;          // under g_workMutex
std::shared_ptr<const Config> g_workerConfig;       // under g_workMutex
bool g_stopWorker = false;                          // under g_workMutex
std::mutex g_logMutex;
std::wstring g_lastSnapshot;  // written by the worker under g_logMutex
bool g_hotkeysOn = false;
UINT g_taskbarCreated = 0;
HICON g_trayIcon = nullptr;  // Meshmixer's, else the program's own

std::wstring Wide(std::string_view s) {
    std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), int(out.size()));
    return out;
}
std::string Utf8(std::wstring_view s) {
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), int(out.size()), nullptr, nullptr);
    return out;
}
std::wstring Stamp(const wchar_t* format) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t text[32];
    swprintf(text, std::size(text), format, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return text;
}
void Log(const std::string& text) {
    std::lock_guard lock(g_logMutex);
    std::ofstream(g_logPath, std::ios::app) << Utf8(Stamp(L"%04d-%02d-%02d %02d:%02d:%02d  ")) << text << '\n';
}
fs::path KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw))) out = raw;
    CoTaskMemFree(raw);
    return out;
}

// ---- tray -------------------------------------------------------------------------------------

NOTIFYICONDATAW TrayData() {
    NOTIFYICONDATAW n{};
    n.cbSize = sizeof n;
    n.hWnd = g_window;
    n.uID = 1;
    return n;
}
void AddTrayIcon() {
    auto n = TrayData();
    n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    n.uCallbackMessage = kTrayMessage;
    n.hIcon = g_trayIcon ? g_trayIcon : LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    wcscpy_s(n.szTip, kTitle);
    Shell_NotifyIconW(NIM_ADD, &n);
}
void Balloon(const std::string& text) {
    auto n = TrayData();
    n.uFlags = NIF_INFO;
    n.dwInfoFlags = NIIF_INFO;
    wcscpy_s(n.szInfoTitle, kTitle);
    wcsncpy_s(n.szInfo, Wide(text).c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &n);
}
void Notify(const std::string& text) {  // callable from the worker thread
    Log(text);
    auto message = std::make_unique<std::string>(text);
    if (PostMessageW(g_window, kNotifyMessage, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
}

// ---- config -----------------------------------------------------------------------------------

Config LoadConfig() {
    if (!fs::exists(g_configPath)) std::ofstream(g_configPath, std::ios::binary) << kDefaultConfig;
    std::ifstream in(g_configPath, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), {});
    Config config;
    std::string section, problems;
    std::string_view body = text;
    if (body.starts_with("\xEF\xBB\xBF")) body.remove_prefix(3);
    for (std::string_view line : mm::Split(body, '\n')) {
        if (line.front() == ';' || line.front() == '#') continue;
        if (line.front() == '[') { section = std::string(line); continue; }
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) { problems += "\nNot understood: " + std::string(line); continue; }
        const std::string key(mm::Trim(line.substr(0, eq))), value(mm::Trim(line.substr(eq + 1)));
        if (section == "[App]") {
            if (key == "MeshmixerPath") config.meshmixerPath = Wide(value);
            else if (key == "Maximise") config.maximise = value != "0";
            else if (key == "RememberTools") config.rememberTools = value != "0";
            else if (key == "Icon") config.meshmixerIcon = value != "Meshmixtended";
            else problems += "\nUnknown setting: " + key;
        } else if (section == "[Meshmixer]") {
            if (key.find('/') == std::string::npos) problems += "\nNeeds Section/Key: " + key;
            else config.meshmixerIni.push_back({key, value});
        } else if (section == "[ToolDefaults]") {
            mm::ToolValue parsed;
            const size_t dot = key.find('.');
            if (dot == std::string::npos || key.size() - dot - 1 >= mm::kNameBytes || !mm::ParseToolValue(value, parsed)) problems += "\nBad tool default: " + std::string(line);
            else config.toolDefaults[key.substr(0, dot)][key.substr(dot + 1)] = parsed;
        } else if (section == "[Actions]") {
            mm::Action action;
            std::string error;
            if (mm::ParseAction(key, value, action, error)) config.actions.push_back(std::move(action));
            else problems += "\n" + error;
        }
    }
    if (!problems.empty()) Notify("Some settings were skipped:" + problems);
    return config;
}

// ---- Meshmixer process -------------------------------------------------------------------------

bool IsTracked(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    for (const Tracked& t : g_tracked) if (t.pid == pid) return true;
    return false;
}
bool AnyMeshmixerRunning() {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return true;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    bool found = false;
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok && !found; ok = Process32NextW(snapshot, &entry))
        found = _wcsicmp(entry.szExeFile, L"meshmixer.exe") == 0;
    CloseHandle(snapshot);
    return found;
}
void SavePath(const std::wstring& path) {  // keeps the file UTF-8, which the Windows ini functions don't
    std::ifstream in(g_configPath, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), {});
    in.close();
    const std::string key = "\nMeshmixerPath=";
    const size_t at = text.find(key);
    if (at == std::string::npos) return;
    const size_t start = at + key.size();
    text.replace(start, std::min(text.find_first_of("\r\n", start), text.size()) - start, Utf8(path));
    std::ofstream(g_configPath, std::ios::binary) << text;
}
struct Modal { Modal() { ++g_modal; } ~Modal() { --g_modal; } };  // keeps the mod alive while a dialog is open

std::wstring FindMeshmixer() {
    std::vector<fs::path> candidates{g_config.meshmixerPath};
    for (const auto& root : {KnownFolder(FOLDERID_ProgramFiles), KnownFolder(FOLDERID_ProgramFilesX86)})
        if (!root.empty()) candidates.push_back(root / L"Autodesk" / L"Meshmixer" / L"meshmixer.exe");
    std::error_code ec;
    for (const auto& path : candidates) if (!path.empty() && fs::is_regular_file(path, ec)) return path.wstring();
    const Modal modal;
    wchar_t file[MAX_PATH] = L"meshmixer.exe";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = g_window;
    dialog.lpstrFilter = L"meshmixer.exe\0meshmixer.exe\0";
    dialog.lpstrFile = file;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrTitle = L"Where is meshmixer.exe?";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return {};
    g_config.meshmixerPath = file;
    SavePath(file);
    return file;
}
fs::path SelfPath() {
    wchar_t self[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    return self;
}
std::wstring IconFile(const std::wstring& meshmixer) { return g_config.meshmixerIcon ? meshmixer : SelfPath().wstring(); }
void UseMeshmixerIcon(const std::wstring& meshmixer) {
    HICON small = nullptr;
    if (g_trayIcon || !g_config.meshmixerIcon || ExtractIconExW(meshmixer.c_str(), 0, nullptr, &small, 1) == 0 || !small) return;
    auto n = TrayData();
    n.uFlags = NIF_ICON;
    n.hIcon = small;
    Shell_NotifyIconW(NIM_MODIFY, &n);
    g_trayIcon = small;  // for when Explorer starts again
}
struct Pins { std::vector<pin::Shortcut> stock, ours; };
Pins FindPins(const std::wstring& meshmixer) {
    Pins pins;
    for (auto& shortcut : pin::Pinned(KnownFolder(FOLDERID_RoamingAppData))) {
        if (pin::SameFile(shortcut.target, meshmixer)) pins.stock.push_back(std::move(shortcut));
        else if (pin::SameFile(shortcut.target.filename(), L"Meshmixtended.exe")) pins.ours.push_back(std::move(shortcut));
    }
    return pins;
}
void PointPins(const std::vector<pin::Shortcut>& pins, const std::wstring& meshmixer, bool toUs) {
    for (const auto& shortcut : pins) {
        const bool done = toUs ? pin::Point(shortcut, SelfPath(), IconFile(meshmixer), pin::kIdentity) : pin::Point(shortcut, meshmixer, meshmixer, nullptr);
        if (!done) Notify("Could not change the icon pinned to the taskbar.");
        else Log(toUs ? "The pinned icon opens Meshmixtended." : "The pinned icon opens Meshmixer.");
    }
}
// The pinned Meshmixer icon can open this program. Asked once; the tray menu has it too.
void OfferPin(const std::wstring& meshmixer) {
    const Pins pins = FindPins(meshmixer);
    std::vector<pin::Shortcut> moved;
    for (const auto& shortcut : pins.ours) if (!pin::SameFile(shortcut.target, SelfPath())) moved.push_back(shortcut);
    PointPins(moved, meshmixer, true);  // made by a copy in another folder
    const fs::path asked = g_dataDir / L"pin-asked.txt";
    std::error_code ec;
    bool stock = !pins.stock.empty();
    if (stock && pins.ours.empty() && !fs::exists(asked, ec)) {
        std::ofstream(asked) << "The question about the pinned Meshmixer icon was answered.\n";
        const Modal modal;
        if (MessageBoxW(nullptr, L"The Meshmixer icon pinned to your taskbar starts Meshmixer without Meshmixtended.\n\nShould it open Meshmixtended from now on? The tray icon's menu can change it back.",
                        kTitle, MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) == IDYES) {
            PointPins(pins.stock, meshmixer, true);
            stock = false;
        }
    }
    // For MeshmixtendedCore.dll: the icon to show, and whether to join a pinned icon that is still Meshmixer's.
    SetEnvironmentVariableW(L"MESHMIXTENDED_LOOK", !g_config.meshmixerIcon ? L"own" : stock ? L"stock" : L"meshmixer");
}
void SwitchPin() {
    const std::wstring meshmixer = FindMeshmixer();
    const Pins pins = FindPins(meshmixer);
    if (meshmixer.empty()) return;
    if (pins.stock.empty() && pins.ours.empty()) return Balloon("Meshmixer isn't pinned to the taskbar.");
    const bool toUs = pins.ours.empty();
    PointPins(toUs ? pins.stock : pins.ours, meshmixer, toUs);
    Balloon(toUs ? "The pinned icon opens Meshmixtended from now on." : "The pinned icon opens Meshmixer from now on.");
}
void LogVersion(const std::wstring& exe) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &ignored);
    std::vector<uint8_t> data(size);
    VS_FIXEDFILEINFO* info = nullptr;
    UINT length = 0;
    std::string version = "unknown";
    if (size && GetFileVersionInfoW(exe.c_str(), 0, size, data.data()) && VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &length) && info)
        version = std::to_string(HIWORD(info->dwFileVersionMS)) + "." + std::to_string(LOWORD(info->dwFileVersionMS)) + "." +
                  std::to_string(HIWORD(info->dwFileVersionLS)) + "." + std::to_string(LOWORD(info->dwFileVersionLS));
    Log("Starting " + Utf8(exe) + " version " + version);
}
fs::path MeshmixerIni() { return KnownFolder(FOLDERID_RoamingAppData) / L"Autodesk" / L"meshmixer.ini"; }
// Meshmixer 3.5.474 opens its control port only if this key exists when it starts (read at RVA 0x45782c).
constexpr wchar_t kPortKey[] = L"EnableRemoteStoredCommandServer";
void ApplyMeshmixerIni() {
    const fs::path ini = MeshmixerIni();
    std::error_code ec;
    fs::create_directories(ini.parent_path(), ec);
    const fs::path backup = ini.wstring() + L".before-meshmixtended";
    if (fs::exists(ini, ec) && !fs::exists(backup, ec) && !fs::copy_file(ini, backup, ec)) { Notify("Could not back up meshmixer.ini, so it was left alone."); return; }
    if (!WritePrivateProfileStringW(L"Options", kPortKey, L"true", ini.c_str())) Notify("Could not switch on Meshmixer's control port.");
    for (const Setting& s : g_config.meshmixerIni) {
        const size_t slash = s.key.find('/');
        if (!WritePrivateProfileStringW(Wide(s.key.substr(0, slash)).c_str(), Wide(s.key.substr(slash + 1)).c_str(), Wide(s.value).c_str(), ini.c_str()))
            Notify("Could not write " + s.key + " to meshmixer.ini.");
    }
}
// Loads MeshmixtendedCore.dll into the Meshmixer we just started and runs its Start(). The mod still
// works without it, minus the parts that live inside Meshmixer.
bool g_coreLoaded = false;
bool LoadCore(HANDLE process, DWORD pid) {
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const std::wstring dll = fs::path(self).replace_filename(L"MeshmixtendedCore.dll").wstring();
    std::error_code ec;
    if (!fs::is_regular_file(dll, ec)) { Log("MeshmixtendedCore.dll is missing."); return false; }
    WaitForInputIdle(process, 30000);
    const size_t bytes = (dll.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process, nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!remote || !WriteProcessMemory(process, remote, dll.c_str(), bytes, nullptr)) return false;
    const auto run = [&](LPTHREAD_START_ROUTINE entry, void* argument, DWORD waitMs) {
        const HANDLE thread = CreateRemoteThread(process, nullptr, 0, entry, argument, 0, nullptr);
        if (!thread) return false;
        const bool finished = waitMs == 0 || WaitForSingleObject(thread, waitMs) == WAIT_OBJECT_0;
        CloseHandle(thread);
        return finished;
    };
    // kernel32 sits at the same address in every process of one Windows session.
    const auto load = reinterpret_cast<LPTHREAD_START_ROUTINE>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW")));
    if (!run(load, remote, 30000)) return false;  // keep the buffer: the thread may still be reading it
    VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    uintptr_t base = 0;
    const HANDLE modules = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    if (modules != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W entry{};
        entry.dwSize = sizeof entry;
        for (BOOL ok = Module32FirstW(modules, &entry); ok && !base; ok = Module32NextW(modules, &entry))
            if (!_wcsicmp(entry.szModule, L"MeshmixtendedCore.dll")) base = reinterpret_cast<uintptr_t>(entry.modBaseAddr);
        CloseHandle(modules);
    }
    if (!base) return false;
    const HMODULE local = LoadLibraryExW(dll.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!local) return false;
    const auto start = reinterpret_cast<uintptr_t>(reinterpret_cast<void*>(GetProcAddress(local, "Start")));
    const uintptr_t offset = start ? start - reinterpret_cast<uintptr_t>(local) : 0;
    FreeLibrary(local);
    return offset && run(reinterpret_cast<LPTHREAD_START_ROUTINE>(base + offset), nullptr, 0);
}
// Every window gets a control port of its own, so several can be open, next to a regular Meshmixer too.
// 3.5.474 has the number in its code (mov r8d, 45007 at RVA 0x450dd7) and uses it once, while starting.
uint16_t FreePort() {
    std::lock_guard lock(g_portsMutex);
    for (uint16_t port = 45100; port < 45200; ++port)  // a window still starting has its port, but hasn't opened it yet
        if (!mm::PortOwner(port) && std::none_of(g_ports.begin(), g_ports.end(), [&](const auto& p) { return p.second == port; })) return port;
    return mm::kMeshmixerPort;
}
uint16_t GivePort(HANDLE process, bool& known) {
    constexpr uintptr_t kPortCode = 0x450DD7;
    constexpr uint8_t kStock[] = {0x41, 0xB8, 0xCF, 0xAF, 0x00, 0x00};
    using Query = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
    struct { void* reserved; uint8_t* peb; void* rest[4]; } basic{};
    uint8_t* base = nullptr;
    uint8_t code[sizeof kStock]{};
    if (!query || query(process, 0, &basic, sizeof basic, nullptr) < 0 ||
        !ReadProcessMemory(process, basic.peb + 0x10, &base, sizeof base, nullptr) ||  // PEB.ImageBaseAddress
        !ReadProcessMemory(process, base + kPortCode, code, sizeof code, nullptr) || memcmp(code, kStock, sizeof code)) return mm::kMeshmixerPort;
    known = true;
    const uint16_t port = FreePort();
    DWORD protect = 0;
    if (!VirtualProtectEx(process, base + kPortCode, sizeof code, PAGE_EXECUTE_READWRITE, &protect)) return mm::kMeshmixerPort;
    const bool written = WriteProcessMemory(process, base + kPortCode + 2, &port, sizeof port, nullptr);
    VirtualProtectEx(process, base + kPortCode, sizeof code, protect, &protect);
    FlushInstructionCache(process, base + kPortCode, sizeof code);
    return written ? port : mm::kMeshmixerPort;
}
// Puts Meshmixtended in the "Open with" list of scan files, so Windows can be told to always use it.
void OfferForScans(const std::wstring& meshmixer) {
    const std::wstring classes = L"Software\\Classes\\", id = L"Meshmixtended.Scan", quoted = L"\"" + SelfPath().wstring() + L"\"";
    const std::wstring icon = L"\"" + IconFile(meshmixer) + L"\",0";
    bool changed = false;
    const auto set = [&](const std::wstring& key, const wchar_t* name, const std::wstring& text) {
        wchar_t now[1024] = L"";
        DWORD size = sizeof now;
        if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_SZ, nullptr, now, &size) == ERROR_SUCCESS && text == now) return;
        changed |= RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, text.c_str(), DWORD((text.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    };
    set(classes + id, nullptr, L"3D scan");
    // The second one is Windows' own entry, made when the program is picked by hand. It keeps the folder the
    // program was in at the time.
    for (const std::wstring& entry : {id, std::wstring(L"Applications\\Meshmixtended.exe")}) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, (classes + entry).c_str(), 0, KEY_READ, &key) == ERROR_SUCCESS) RegCloseKey(key);
        else if (entry != id) continue;
        set(classes + entry + L"\\DefaultIcon", nullptr, icon);
        set(classes + entry + L"\\shell\\open", L"FriendlyAppName", L"Meshmixtended");
        set(classes + entry + L"\\shell\\open\\command", nullptr, quoted + L" \"%1\"");
    }
    for (const wchar_t* type : {L".stl", L".obj", L".ply", L".mix"}) set(classes + type + L"\\OpenWithProgids", id.c_str(), L"");
    if (changed) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}
bool Launch(const std::vector<std::wstring>& files) {
    const std::wstring exe = FindMeshmixer();
    if (exe.empty()) return false;
    UseMeshmixerIcon(exe);
    OfferForScans(exe);
    OfferPin(exe);
    ApplyMeshmixerIni();
    LogVersion(exe);
    std::wstring command = L"\"" + exe + L"\"";
    for (const auto& file : files) command += L" \"" + file + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, fs::path(exe).parent_path().c_str(), &startup, &process)) {
        const DWORD error = GetLastError();
        Log("CreateProcess failed: " + std::to_string(error));
        const Modal modal;
        MessageBoxW(nullptr, error == ERROR_ELEVATION_REQUIRED
            ? L"meshmixer.exe is set to run as administrator. Right-click it > Properties > Compatibility, untick \"Run this program as an administrator\", then try again."
            : (L"Could not start Meshmixer (Windows error " + std::to_wstring(error) + L").").c_str(), kTitle, MB_ICONERROR);
        return false;
    }
    bool known = false;
    const uint16_t port = GivePort(process.hProcess, known);
    { std::lock_guard lock(g_portsMutex); g_ports[process.dwProcessId] = port; }
    ResumeThread(process.hThread);
    CloseHandle(process.hThread);
    g_tracked.push_back({process.dwProcessId, process.hProcess});
    g_coreLoaded = known && LoadCore(process.hProcess, process.dwProcessId);
    if (!known) Notify("This is not Meshmixer 3.5.474, so the fixes, keybinds and folders are off. Hotkeys and remembered settings may still work.");
    else if (!g_coreLoaded) Notify("The part that runs inside Meshmixer did not load. Hotkeys and remembered settings still work.");
    return true;
}

// ---- actions (worker thread) ---------------------------------------------------------------------

bool WaitForFile(const fs::path& path) {
    const ULONGLONG deadline = GetTickCount64() + kFileTimeoutMs;
    uintmax_t last = 0;
    int stable = 0;
    while (GetTickCount64() < deadline) {
        std::error_code ec;
        const uintmax_t size = fs::file_size(path, ec);
        stable = !ec && size > 0 && size == last ? stable + 1 : 0;
        if (stable >= 3) return true;
        last = ec ? 0 : size;
        Sleep(200);
    }
    return false;
}

// Applies starting values to tools and remembers the last choices. Worker thread only.
class ToolMemory {
public:
    ToolMemory() {
        for (const auto& tool : mm::Tools())
            for (const auto* list : {&tool.has, &tool.lacks})
                for (const auto& name : *list) if (std::find(probe_.begin(), probe_.end(), name) == probe_.end()) probe_.push_back(name);
    }
    // Which window the next calls are about. Each has its own open tool.
    void Window(DWORD pid) {
        if (pid == window_) return;
        open_[window_] = now_;
        window_ = pid;
        now_ = open_[pid];
    }
    void Load() {
        std::ifstream in(g_rememberedPath);
        for (std::string line; std::getline(in, line);) {
            const size_t dot = line.find('.'), eq = line.find('=');
            mm::ParamValue v;
            if (dot != std::string::npos && eq != std::string::npos && dot < eq && mm::ParseValue(mm::Trim(std::string_view(line).substr(eq + 1)), v))
                last_[line.substr(0, dot)][line.substr(dot + 1, eq - dot - 1)] = v;
        }
    }
    // The open tool gets the last values used, over the starting values in the settings. Until that has
    // worked nothing on screen is the user's choice, so nothing is stored.
    void Apply(mm::Remote& remote, const Config& config, const mm::ToolInfo& tool) {
        now_ = {&tool, State::Fresh};
        std::map<std::string, mm::ToolValue> values;
        if (const auto it = config.toolDefaults.find(tool.name); it != config.toolDefaults.end()) values = it->second;
        if (config.rememberTools)
            if (const auto it = last_.find(tool.name); it != last_.end())
                for (const auto& name : tool.remember) if (const auto v = it->second.find(name); v != it->second.end()) values[name] = {v->second, false};
        std::vector<std::string> names;
        for (const auto& [name, value] : values) names.push_back(name);
        bool changed = false;
        if (!names.empty()) {
            const auto now = remote.Get(names);  // failing here, it is tried again on the next poll
            now_.state = State::Failed;          // failing below, some values may be written: leave the rest to the user
            for (size_t i = 0; i < names.size(); ++i)
                if (now[i]) changed |= Write(remote, names[i], *now[i], values[names[i]]);
            if (changed && tool.update) remote.Send(mm::ToolButton("update"), mm::CommandType::ToolParameter, kGeometryTimeoutMs);
        }
        now_.state = State::Applied;
        Log("Opened " + tool.name + (changed ? " with your settings." : "."));
    }
    void Poll(const Config& config) {
        mm::Remote remote(kPollTimeoutMs);
        // The tool and its values come from one answer: it may be closed before the next one.
        const mm::ToolInfo* before = now_.tool;
        std::vector<std::string> ask = probe_;
        if (before) ask.insert(ask.end(), before->remember.begin(), before->remember.end());
        const auto answer = remote.Get(ask);
        const mm::ToolInfo* open = Identify(answer);
        if (!open) { now_ = {}; KeepScanSelected(remote); return; }
        if (open != before || now_.state == State::Fresh) {
            if (config.rememberTools && open->name == "volumeBrush" && (!before || before->name != "surfaceBrush") && Remembered("sculpt", "surface")) {
                remote.Send(mm::BeginTool("surfaceBrush"), mm::CommandType::BeginTool, kGeometryTimeoutMs);  // Sculpt always opens on Volume
                open = &Find("surfaceBrush");
            }
            Apply(remote, config, *open);
            return;
        }
        if (now_.state != State::Applied || !config.rememberTools) return;
        Values values;
        for (size_t i = 0; i < open->remember.size(); ++i) if (const auto& value = answer[probe_.size() + i]) values[open->remember[i]] = *value;
        if (open->name == "volumeBrush" || open->name == "surfaceBrush") Store("sculpt", {{"surface", open->name == "surfaceBrush"}});
        Store(open->name, values);
    }
    void Started(mm::Remote& remote, const Config& config, const std::string& name) {  // begun by one of our actions
        for (const auto& tool : mm::Tools()) {
            if (tool.name != name) continue;
            try { Apply(remote, config, tool); }
            catch (const mm::RemoteError&) { if (now_.state != State::Fresh) throw; }  // still calculating: the next poll does it
            return;
        }
        now_ = {};
    }

private:
    using Values = std::map<std::string, mm::ParamValue>;

    static const mm::ToolInfo& Find(std::string_view name) { return *std::find_if(mm::Tools().begin(), mm::Tools().end(), [&](const auto& t) { return t.name == name; }); }
    const mm::ToolInfo* Identify(const std::vector<std::optional<mm::ParamValue>>& present) const {
        const auto has = [&](const std::string& name) { return present[size_t(std::find(probe_.begin(), probe_.end(), name) - probe_.begin())].has_value(); };
        for (const auto& tool : mm::Tools())
            if (std::all_of(tool.has.begin(), tool.has.end(), has) && std::none_of(tool.lacks.begin(), tool.lacks.end(), has)) return &tool;
        return nullptr;
    }
    // With one scan open there is nothing to choose between, yet undo can leave it deselected: it turns
    // dull and every tool stops responding until it is picked again.
    static void KeepScanSelected(mm::Remote& remote) {
        const auto selected = remote.Send(mm::Scene(mm::SceneType::ListSelected), mm::CommandType::Scene);
        if (!selected.ok || !selected.objects.empty()) return;
        const auto all = remote.Send(mm::Scene(mm::SceneType::ListObjects), mm::CommandType::Scene);
        if (!all.ok || all.objects.size() != 1) return;
        remote.Send(mm::Scene(mm::SceneType::SelectObjects, {}, all.objects), mm::CommandType::Scene);
        Log("The scan had been deselected. Selected it again.");
    }
    bool Remembered(const std::string& group, const std::string& key) {
        const bool* on = std::get_if<bool>(&last_[group][key]);
        return on && *on;
    }
    // Plain length parameters are in Meshmixer's internal scene units; the ones ending in World are real.
    static bool Write(mm::Remote& remote, const std::string& param, const mm::ParamValue& now, const mm::ToolValue& wanted) {
        mm::ParamValue raw = wanted.value;
        if (wanted.millimetres) {
            const auto reply = remote.Send(mm::ConvertScalar(mm::QueryType::ScalarToScene, std::get<float>(raw)), mm::CommandType::GenericQuery, kGeometryTimeoutMs);
            const float* f = reply.value ? std::get_if<float>(&*reply.value) : nullptr;
            if (!reply.ok || !f || !std::isfinite(*f)) throw mm::RemoteError("Could not convert millimetres.");
            raw = *f;
        }
        if (raw.index() != now.index() || Same(raw, now)) return false;
        remote.Send(mm::SetParam(param, raw), mm::CommandType::ToolParameter, kGeometryTimeoutMs);  // 3.5.474 always answers "not OK" to a set
        return true;
    }
    static bool Same(const mm::ParamValue& a, const mm::ParamValue& b) {
        const float *x = std::get_if<float>(&a), *y = std::get_if<float>(&b);
        return x && y ? std::fabs(*x - *y) <= 1e-5f * std::max(1.0f, std::fabs(*x)) : a == b;
    }
    void Store(const std::string& tool, const Values& now) {
        Values& last = last_[tool];
        bool changed = false;
        for (const auto& [name, value] : now) {
            const auto it = last.find(name);
            if (it != last.end() && it->second.index() == value.index() && Same(it->second, value)) continue;
            last[name] = value;
            changed = true;
        }
        if (!changed) return;
        const fs::path temp = g_rememberedPath.wstring() + L".tmp";
        {
            std::ofstream out(temp, std::ios::trunc);
            for (const auto& [name, values] : last_)
                for (const auto& [param, value] : values) out << name << '.' << param << '=' << mm::FormatToolValue({value, false}) << '\n';
            if (!out.flush()) { Log("Could not save the remembered tool settings."); return; }
        }
        std::error_code ec;
        fs::rename(temp, g_rememberedPath, ec);
        if (ec) Log("Could not save the remembered tool settings.");
    }

    std::vector<std::string> probe_;
    std::map<std::string, Values> last_;
    enum class State { Fresh, Failed, Applied };
    struct Open { const mm::ToolInfo* tool = nullptr; State state = State::Fresh; };
    Open now_;
    DWORD window_ = 0;
    std::map<DWORD, Open> open_;
};
ToolMemory g_memory;

class Runner {
public:
    explicit Runner(const Config& config) : config_(config) {}
    std::string Run(const mm::Action& action) {
        for (const mm::Step& step : action.steps) Do(step);
        return note_;
    }

private:
    std::vector<int32_t> Objects() {
        const auto reply = remote_.Send(mm::Scene(mm::SceneType::ListObjects), mm::CommandType::Scene);
        if (!reply.ok || reply.objects.empty()) throw mm::RemoteError("There is nothing open.");
        return reply.objects;
    }
    void SetParameter(const std::string& name, const mm::ParamValue& value) {
        if (!remote_.Send(mm::SetParam(name, value), mm::CommandType::ToolParameter).ok) Log("Problem setting " + name);
    }
    fs::path Export() {
        std::error_code ec;
        fs::create_directories(g_snapshotDir, ec);
        const fs::path path = g_snapshotDir / (Stamp(L"%04d%02d%02d-%02d%02d%02d") + L".mix");
        if (fs::exists(path, ec)) throw mm::RemoteError("A snapshot was already made this second. Try again.");
        const std::string name = Utf8(path.generic_wstring());
        if (name.size() > mm::kMaxPathBytes) throw mm::RemoteError("The Documents path is too long.");
        if (!remote_.Send(mm::Scene(mm::SceneType::ExportMix, name), mm::CommandType::Scene, kFileTimeoutMs).ok || !WaitForFile(path)) throw mm::RemoteError("The snapshot was not written. Nothing was closed or changed.");
        std::lock_guard lock(g_logMutex);
        g_lastSnapshot = path.wstring();
        return path;
    }
    void Do(const mm::Step& step) {
        using enum mm::StepKind;
        switch (step.kind) {
            case RequireSelection:
                if (!remote_.Send(mm::Select(mm::SelectType::HasValidSelection), mm::CommandType::Select).ok) throw mm::RemoteError("Select an area first.");
                break;
            case CancelIfTool:
                if (remote_.Send(mm::GetParam(step.name), mm::CommandType::ToolParameter).ok)
                    remote_.Send(mm::CompleteTool(false), mm::CommandType::CompleteTool);
                break;
            case SelectAll:
                remote_.Send(mm::BeginTool("select"), mm::CommandType::BeginTool);
                remote_.Send(mm::Select(mm::SelectType::All), mm::CommandType::Select, kGeometryTimeoutMs);
                break;
            case SelectUtility: remote_.Send(mm::Select(mm::SelectType::Utility, step.name), mm::CommandType::Select, kGeometryTimeoutMs); break;
            case Begin:
                remote_.Send(mm::BeginTool(step.name), mm::CommandType::BeginTool, kGeometryTimeoutMs);
                g_memory.Started(remote_, config_, step.name);
                break;
            case Set: SetParameter(step.name, step.value); break;
            case Accept:
            case Cancel: remote_.Send(mm::CompleteTool(step.kind == Accept), mm::CommandType::CompleteTool, kGeometryTimeoutMs); break;
            case Compact:
                for (int32_t id : Objects()) remote_.Send(mm::Scene(mm::SceneType::CompactMesh, {}, {id}), mm::CommandType::Scene, kGeometryTimeoutMs);
                break;
            case Snapshot: note_ = "Snapshot saved: " + Utf8(Export().filename().wstring()); break;
            case Reopen: {
                const size_t before = Objects().size();
                const fs::path path = Export();
                const std::string file = Utf8(path.filename().wstring());
                if (!remote_.Send(mm::Scene(mm::SceneType::OpenMix, Utf8(path.generic_wstring())), mm::CommandType::Scene, kFileTimeoutMs).ok)
                    throw mm::RemoteError("The snapshot could not be reopened. Your scene is saved in " + file);
                const auto after = remote_.Send(mm::Scene(mm::SceneType::ListObjects), mm::CommandType::Scene, kFileTimeoutMs).objects.size();
                if (after != before)
                    throw mm::RemoteError("Check your scene: it had " + std::to_string(before) + " objects and now has " + std::to_string(after) + ". Snapshot: " + file);
                note_ = "Reopened from " + file + ". Use Save As to keep your own file name.";
                break;
            }
        }
    }
    mm::Remote remote_{kCommandTimeoutMs};
    const Config& config_;
    std::string note_;
};

// Points the worker at one window. False while its port isn't open.
bool TalkTo(DWORD pid) {
    uint16_t port = 0;
    { std::lock_guard lock(g_portsMutex); if (const auto it = g_ports.find(pid); it != g_ports.end()) port = it->second; }
    if (!port || mm::PortOwner(port) != pid) return false;
    mm::g_port = port;
    g_memory.Window(pid);
    return true;
}
void WorkerLoop() {
    g_memory.Load();
    ULONGLONG nextPoll = 0;
    std::string lastPollError;
    for (;;) {
        std::function<void()> job;
        std::shared_ptr<const Config> config;
        {
            std::unique_lock lock(g_workMutex);
            g_workReady.wait_for(lock, std::chrono::milliseconds(kPollEveryMs), [] { return g_stopWorker || !g_jobs.empty(); });
            if (g_stopWorker) return;
            if (!g_jobs.empty()) { job = std::move(g_jobs.front()); g_jobs.pop_front(); }
            config = g_workerConfig;
        }
        if (job) {
            try { job(); }
            catch (const std::exception& e) { Notify(e.what()); }
            g_busy = false;
        } else if (const DWORD front = g_frontPid; config && front && GetTickCount64() >= nextPoll) {
            // Meshmixer can't answer while it is computing, so a missed poll is normal.
            try {
                if (TalkTo(front)) g_memory.Poll(*config);
            }
            catch (const std::exception& e) {
                nextPoll = GetTickCount64() + kPollRetryMs;
                if (lastPollError != e.what()) Log(std::string("Watching tools paused: ") + e.what());
                lastPollError = e.what();
            }
        }
    }
}
void StartWork(std::function<void()> work) {
    if (g_busy.exchange(true)) { Balloon("Still working on the last action."); return; }
    { std::lock_guard lock(g_workMutex); g_jobs.push_back(std::move(work)); }
    g_workReady.notify_one();
}
void UseConfig(Config config) {
    g_config = std::move(config);
    std::lock_guard lock(g_workMutex);
    g_workerConfig = std::make_shared<const Config>(g_config);
}
void RequireWindow(const std::vector<DWORD>& allowed) {
    if (std::none_of(allowed.rbegin(), allowed.rend(), TalkTo))
        throw mm::RemoteError("The window's control port is closed. Close every Meshmixer window and start Meshmixtended again.");
}
std::vector<DWORD> TargetPids() {
    if (const DWORD front = g_frontPid) return {front};
    std::vector<DWORD> out;
    for (const Tracked& t : g_tracked) out.push_back(t.pid);
    // From the tray no window is in front. The search runs from the back: last used first.
    std::stable_partition(out.begin(), out.end(), [](DWORD pid) { return pid != g_lastPid; });
    return out;
}
void RunAction(size_t index) {
    if (index >= g_config.actions.size()) return;
    StartWork([config = g_workerConfig, index, pids = TargetPids()] {
        RequireWindow(pids);
        const mm::Action& action = config->actions[index];
        Log("Action: " + action.name);
        const std::string note = Runner(*config).Run(action);
        if (!note.empty()) Notify(note);
    });
}
void TestConnection() {
    StartWork([pids = TargetPids()] {
        RequireWindow(pids);
        mm::Remote remote(kCommandTimeoutMs);
        const auto list = remote.Send(mm::Scene(mm::SceneType::ListObjects), mm::CommandType::Scene);
        Notify("Connected. Objects in the scene: " + std::to_string(list.objects.size()));
    });
}

// ---- windows and hotkeys ---------------------------------------------------------------------------

void UpdateHotkeys() {
    const HWND front = GetForegroundWindow();
    // Only the main window: hotkeys must not act underneath Save As or "Save changes?".
    const bool want = front && g_windows.count(front) && IsWindowEnabled(front);
    DWORD pid = 0;
    if (want) GetWindowThreadProcessId(front, &pid);
    g_frontPid = pid;
    if (pid) g_lastPid = pid;
    if (want == g_hotkeysOn) return;
    g_hotkeysOn = want;
    for (size_t i = 0; i < g_config.actions.size(); ++i) {
        const auto& action = g_config.actions[i];
        if (!action.hotkey.key || g_coreLoaded) continue;  // loaded, it handles keys itself so they can be rebound
        const UINT mods = MOD_NOREPEAT | (action.hotkey.ctrl ? MOD_CONTROL : 0) | (action.hotkey.alt ? MOD_ALT : 0) | (action.hotkey.shift ? MOD_SHIFT : 0);
        if (!want) UnregisterHotKey(g_window, int(i));
        else if (!RegisterHotKey(g_window, int(i), mods, UINT(action.hotkey.key))) Log("Another program already uses " + action.keyText);
    }
}
void DropHotkeys() {
    if (g_hotkeysOn) for (size_t i = 0; i < g_config.actions.size(); ++i) UnregisterHotKey(g_window, int(i));
    g_hotkeysOn = false;
}
void ConsiderWindow(HWND hwnd) {
    if (g_windows.count(hwnd) || !IsWindowVisible(hwnd) || GetAncestor(hwnd, GA_ROOT) != hwnd || GetWindow(hwnd, GW_OWNER)) return;
    constexpr LONG_PTR main = WS_CAPTION | WS_THICKFRAME | WS_MAXIMIZEBOX;
    if ((GetWindowLongPtrW(hwnd, GWL_STYLE) & main) == main && IsTracked(hwnd)) g_windows.emplace(hwnd, MaximiseState{});
}
void MaximiseWindows() {
    for (auto it = g_windows.begin(); it != g_windows.end();) {
        MaximiseState& s = it->second;
        if (!IsWindow(it->first)) { it = g_windows.erase(it); continue; }
        if (g_config.maximise && !s.done && !IsIconic(it->first)) {
            if (IsZoomed(it->first)) ++s.stable;
            else { s.stable = 0; ShowWindowAsync(it->first, SW_MAXIMIZE); }
            s.done = s.stable >= kStablePolls || ++s.attempts >= kMaxMaximiseAttempts;
        }
        ++it;
    }
}
std::wstring CrashPlace(DWORD pid) {  // written by the part inside Meshmixer, see core/crash.hpp
    const fs::path own = g_dataDir / (L"crash-" + std::to_wstring(pid) + L".txt"), file = g_dataDir / L"crash.txt";
    std::error_code ec;
    if (!fs::exists(own, ec)) return {};
    fs::rename(own, file, ec);
    std::ifstream in(file);
    std::string what, where;
    if (!std::getline(in, what) || !std::getline(in, where)) return {};
    while (!where.empty() && where.back() == '\r') where.pop_back();
    return L"\n\nWhere: " + Wide(where) + L"\nMore in " + file.wstring();
}
void CheckProcesses() {
    for (auto it = g_tracked.begin(); it != g_tracked.end();) {
        if (WaitForSingleObject(it->process, 0) != WAIT_OBJECT_0) { ++it; continue; }
        DWORD code = 0;
        GetExitCodeProcess(it->process, &code);
        CloseHandle(it->process);
        const DWORD pid = it->pid;
        { std::lock_guard lock(g_portsMutex); g_ports.erase(it->pid); }
        it = g_tracked.erase(it);
        Log("Meshmixer closed with code " + std::to_string(code));
        if (code >= 0xC0000000 || code == 3) {  // 3: Meshmixer gave up by itself
            std::wstring snapshot;
            { std::lock_guard lock(g_logMutex); snapshot = g_lastSnapshot; }
            const Modal modal;
            MessageBoxW(nullptr, (L"Meshmixtended crashed.\n\nLast snapshot this session: " + (snapshot.empty() ? L"none" : snapshot) + CrashPlace(pid)).c_str(), kTitle, MB_ICONWARNING | MB_SETFOREGROUND);
        }
        it = g_tracked.begin();  // the message box pumps messages, so the list may have changed
    }
    if (g_tracked.empty() && !g_busy && !g_modal) DestroyWindow(g_window);
}
void CALLBACK OnWinEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG object, LONG child, DWORD, DWORD) {
    if (event == EVENT_SYSTEM_FOREGROUND) { UpdateHotkeys(); return; }
    if (hwnd && object == OBJID_WINDOW && child == CHILDID_SELF) {
        if (event == EVENT_OBJECT_DESTROY) g_windows.erase(hwnd);
        else ConsiderWindow(hwnd);
    }
}

void OpenPath(const fs::path& path) { ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void ShowMenu() {
    const HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < g_config.actions.size(); ++i) {
        const auto& a = g_config.actions[i];
        AppendMenuW(menu, MF_STRING, kFirstAction + i, (Wide(a.name) + (a.hotkey.key ? L"\t" + Wide(a.keyText) : L"")).c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTest, L"Test connection");
    AppendMenuW(menu, MF_STRING, kSettings, L"Open settings");
    AppendMenuW(menu, MF_STRING, kReload, L"Reload settings");
    AppendMenuW(menu, MF_STRING, kSnapshots, L"Open snapshots folder");
    AppendMenuW(menu, MF_STRING, kLog, L"Open log");
    AppendMenuW(menu, MF_STRING | (FindPins(FindMeshmixer()).ours.empty() ? MF_UNCHECKED : MF_CHECKED), kPin, L"Pinned icon opens Meshmixtended");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kQuit, L"Turn the extras off (the window stays open)");
    POINT at;
    GetCursorPos(&at);
    SetForegroundWindow(g_window);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, at.x, at.y, 0, g_window, nullptr);
    DestroyMenu(menu);
}
void OnMenu(UINT id) {
    std::error_code ec;
    switch (id) {
        case kSettings: ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + g_configPath.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL); break;
        case kReload: DropHotkeys(); UseConfig(LoadConfig()); UpdateHotkeys(); Balloon("Settings reloaded."); break;
        case kSnapshots: fs::create_directories(g_snapshotDir, ec); OpenPath(g_snapshotDir); break;
        case kTest: TestConnection(); break;
        case kLog: OpenPath(g_logPath); break;
        case kPin: SwitchPin(); break;
        case kQuit:
            if (g_busy) Balloon("Still working on the last action. Try again when it finishes.");
            else DestroyWindow(g_window);
            break;
        default: if (id >= kFirstAction) RunAction(id - kFirstAction);
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == g_taskbarCreated && g_taskbarCreated) { AddTrayIcon(); return 0; }
    switch (message) {
        case WM_COPYDATA: {
            const auto* data = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
            if (data->cbData % sizeof(wchar_t)) return FALSE;
            std::wstring_view text(static_cast<const wchar_t*>(data->lpData), data->cbData / sizeof(wchar_t));
            std::vector<std::wstring> files;
            for (size_t at; (at = text.find(L'\0')) != std::wstring_view::npos; text.remove_prefix(at + 1)) files.emplace_back(text.substr(0, at));
            Launch(files);
            return TRUE;
        }
        case WM_HOTKEY: UpdateHotkeys(); if (g_hotkeysOn && !g_coreLoaded) RunAction(size_t(wParam)); return 0;
        case WM_TIMER: MaximiseWindows(); UpdateHotkeys(); CheckProcesses(); return 0;
        case WM_COMMAND: OnMenu(LOWORD(wParam)); return 0;
        case kAccuracyLowered:  // from the part inside Meshmixer
            Balloon("There is not enough free memory for accuracy " + std::to_string(wParam) + ". Used " + std::to_string(lParam) + " instead.");
            return 0;
        case kNamedAction:  // from the part inside Meshmixer
            for (size_t i = 0; i < g_config.actions.size(); ++i) if (mm::NameHash(g_config.actions[i].name) == UINT(wParam)) { RunAction(i); return 0; }
            Balloon("That action is no longer in the settings.");
            return 0;
        case kTrayMessage: if (lParam == WM_RBUTTONUP || lParam == WM_LBUTTONUP) ShowMenu(); return 0;
        case kNotifyMessage: Balloon(*std::unique_ptr<std::string>(reinterpret_cast<std::string*>(lParam))); return 0;
        case WM_DESTROY: {
            DropHotkeys();
            auto tray = TrayData();
            Shell_NotifyIconW(NIM_DELETE, &tray);
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

std::vector<std::wstring> CommandLineFiles() {
    int count = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::wstring> files;
    for (int i = 1; args && i < count; ++i) { std::error_code ec; files.push_back(fs::absolute(args[i], ec).wstring()); }
    LocalFree(args);
    return files;
}
bool HandToRunningCopy(const std::vector<std::wstring>& files) {
    std::wstring text;
    for (const auto& f : files) { text += f; text += L'\0'; }
    COPYDATASTRUCT data{0, DWORD(text.size() * sizeof(wchar_t)), text.data()};
    for (int i = 0; i < 20; ++i, Sleep(100))
        if (const HWND other = FindWindowW(kClass, nullptr)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(other, &pid);
            AllowSetForegroundWindow(pid);
            return SendMessageW(other, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data)) != 0;
        }
    return false;
}

}  // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
    const auto files = CommandLineFiles();
    const HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\Meshmixtended");
    if (!mutex) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(mutex);
        if (HandToRunningCopy(files)) return 0;
        MessageBoxW(nullptr, L"Meshmixtended is still closing. Try again in a moment.", kTitle, MB_ICONWARNING);
        return 1;
    }

    g_dataDir = KnownFolder(FOLDERID_RoamingAppData) / L"Meshmixtended";
    g_configPath = g_dataDir / L"Meshmixtended.ini";
    g_logPath = g_dataDir / L"log.txt";
    g_rememberedPath = g_dataDir / L"remembered.txt";
    g_snapshotDir = KnownFolder(FOLDERID_Documents) / L"Meshmixtended";
    std::error_code ec;
    fs::create_directories(g_dataDir, ec);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // for shortcuts
    WSADATA wsa;
    if (ec || WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        MessageBoxW(nullptr, L"Could not start.", kTitle, MB_ICONERROR);
        return 1;
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = kClass;
    RegisterClassW(&wc);
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    g_window = CreateWindowW(kClass, kTitle, 0, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (!g_window) return 1;
    AddTrayIcon();
    UseConfig(LoadConfig());
    // DESTROY (0x8001) and SHOW (0x8002) are adjacent.
    const HWINEVENTHOOK objects = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_SHOW, nullptr, OnWinEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    const HWINEVENTHOOK foreground = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, OnWinEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    int result = 1;
    g_worker = std::thread(WorkerLoop);
    if (Launch(files)) {
        SetTimer(g_window, 1, kPollMs, nullptr);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        result = 0;
    } else DestroyWindow(g_window);
    { std::lock_guard lock(g_workMutex); g_stopWorker = true; }
    g_workReady.notify_one();
    g_worker.join();
    if (foreground) UnhookWinEvent(foreground);
    if (objects) UnhookWinEvent(objects);
    if (!AnyMeshmixerRunning()) WritePrivateProfileStringW(L"Options", kPortKey, nullptr, MeshmixerIni().c_str());  // stock starts with the port closed
    for (const Tracked& t : g_tracked) CloseHandle(t.process);
    WSACleanup();
    CoUninitialize();
    CloseHandle(mutex);
    return result;
}
