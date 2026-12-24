#pragma once
#include <atomic>
#include <filesystem>
#include <string>

#include "fast_stl.hpp"
#include "patch.hpp"

namespace core {

// The leading fields of Meshmixer's MeshIO reader object (read from RVA 0x59CDF0 and 0x5A2E10).
struct MsvcWString {  // std::wstring, MSVC x64 layout
    union { wchar_t inline_[8]; const wchar_t* heap; };
    size_t size, capacity;
    const wchar_t* c_str() const { return capacity >= 8 ? heap : inline_; }
};
struct MeshReader { void* vtable; MsvcWString path; };
static_assert(sizeof(MsvcWString) == 32 && offsetof(MeshReader, path) == 8);

using ReadMesh = bool (*)(MeshReader*);
inline ReadMesh g_readStl = nullptr, g_readPly = nullptr;
inline void (*g_stlLog)(const std::string&) = nullptr;
inline void (*g_sawMesh)(const wchar_t* path) = nullptr;  // told about every STL the reader opens
inline constexpr uintmax_t kSmallestFastStl = 2'000'000;  // under this the original reader is instant

inline bool WriteAll(HANDLE file, const void* data, size_t size) {
    const auto* p = static_cast<const uint8_t*>(data);
    while (size) {
        DWORD done = 0;
        const DWORD part = DWORD(std::min<size_t>(size, 64u << 20));
        if (!WriteFile(file, p, part, &done, nullptr) || !done) return false;
        p += done;
        size -= done;
    }
    return true;
}

// Welds `path` and writes it as an indexed file; empty when the original reader should do the work.
inline std::wstring ConvertStl(const wchar_t* path, std::string& note) {
    static constexpr const char* kWhy[] = {"", "not a plain binary STL", "bad numbers", "collapsed triangles", "non-manifold edges", "cracks", "collapsed holes"};
    std::wstring result;
    const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return result;
    LARGE_INTEGER size{};
    std::vector<uint8_t> data;
    bool ok = GetFileSizeEx(file, &size) && uintmax_t(size.QuadPart) >= kSmallestFastStl && size.QuadPart < (int64_t(8) << 30);
    if (ok) {
        data.resize(size_t(size.QuadPart));
        for (size_t at = 0; ok && at < data.size();) {
            DWORD got = 0;
            ok = ReadFile(file, data.data() + at, DWORD(std::min<size_t>(data.size() - at, 64u << 20)), &got, nullptr) && got;
            at += got;
        }
    }
    CloseHandle(file);
    if (!ok) return result;
    IndexedMesh mesh;
    const StlVerdict verdict = ReadBinaryStl(data.data(), data.size(), mesh);
    if (verdict != StlVerdict::Ok) { note = std::string("used Meshmixer's own reader: ") + kWhy[int(verdict)]; return result; }
    data = {};
    wchar_t folder[MAX_PATH + 1];
    if (!GetTempPathW(MAX_PATH, folder)) return result;
    static std::atomic<unsigned> counter = 0;
    std::wstring temp = std::wstring(folder) + L"meshmixtended-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(++counter) + L".ply";
    const HANDLE out = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (out == INVALID_HANDLE_VALUE) return result;
    const std::string header = PlyHeader(mesh);
    ok = WriteAll(out, header.data(), header.size()) && WriteAll(out, mesh.points.data(), mesh.points.size() * 4);
    if (ok) { const auto faces = PlyFaces(mesh); ok = WriteAll(out, faces.data(), faces.size()); }
    ok = CloseHandle(out) && ok;
    if (ok) result = std::move(temp);
    else DeleteFileW(temp.c_str());
    return result;
}

inline bool ReadStlFast(MeshReader* reader) {
    if (g_sawMesh) g_sawMesh(reader->path.c_str());
    std::string note;
    std::wstring temp;
    const ULONGLONG start = GetTickCount64();
    try { temp = ConvertStl(reader->path.c_str(), note); }
    catch (const std::bad_alloc&) { note = "used Meshmixer's own reader: not enough memory"; }
    if (temp.empty()) {
        if (!note.empty() && g_stlLog) g_stlLog("STL import " + note);
        return g_readStl(reader);
    }
    const ULONGLONG welded = GetTickCount64();
    const MsvcWString original = reader->path;  // bitwise: put back untouched below
    reader->path.heap = temp.c_str();
    reader->path.size = temp.size();
    reader->path.capacity = std::max<size_t>(temp.size(), 8);
    const bool ok = g_readPly(reader);
    reader->path = original;
    DeleteFileW(temp.c_str());
    if (g_stlLog) g_stlLog("Fast STL import: welded in " + std::to_string(welded - start) + " ms, read in " + std::to_string(GetTickCount64() - welded) + " ms");
    return ok || g_readStl(reader);
}

inline bool HookStlImport(uint8_t* base, void (*log)(const std::string&)) {
    g_readStl = reinterpret_cast<ReadMesh>(base + 0x5A2E10);
    g_readPly = reinterpret_cast<ReadMesh>(base + 0x5A0260);
    g_stlLog = log;
    uint8_t* site = base + 0x59CE7C;  // call ReadStl in MeshIO's format switch
    uint8_t* stub = AllocateNear(site, 0x1000);
    if (!stub) return false;
    const auto target = reinterpret_cast<uintptr_t>(&ReadStlFast);
    std::vector<uint8_t> code{0x48, 0xB8};  // mov rax, target; jmp rax
    code.insert(code.end(), reinterpret_cast<const uint8_t*>(&target), reinterpret_cast<const uint8_t*>(&target) + 8);
    code.insert(code.end(), {0xFF, 0xE0});
    std::memcpy(stub, code.data(), code.size());
    DWORD old = 0;
    if (!VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &old)) return false;
    return WriteCode(site, Assembler(site).jump({0xE8}, base + 0x5A2E10).code(), Assembler(site).jump({0xE8}, stub).code());
}

}  // namespace core
