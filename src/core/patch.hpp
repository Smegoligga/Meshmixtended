#pragma once
// In-memory patches for one exact build of meshmixer.exe. The file on disk is never touched.
#include <windows.h>

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace core {

// Autodesk Meshmixer 3.5.474 (11.5.474), x64. sha256 73a5b989...69e03b
inline constexpr DWORD kImageSize = 0x1928000;
inline constexpr uintptr_t kPreferredBase = 0x140000000;

inline uint8_t* Base() { return reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr)); }

class Assembler {  // just enough to lay out a stub: raw bytes and rel32 jumps
public:
    explicit Assembler(uint8_t* at) : at_(at) {}
    Assembler& bytes(const std::vector<uint8_t>& b) { code_.insert(code_.end(), b.begin(), b.end()); return *this; }
    Assembler& jump(std::initializer_list<uint8_t> opcode, const uint8_t* target) {
        bytes(opcode);
        const auto rel = int32_t(target - (at_ + code_.size() + 4));
        const auto* p = reinterpret_cast<const uint8_t*>(&rel);
        code_.insert(code_.end(), p, p + 4);
        return *this;
    }
    const std::vector<uint8_t>& code() const { return code_; }
private:
    uint8_t* at_;
    std::vector<uint8_t> code_;
};

inline uint8_t* AllocateNear(uint8_t* target, size_t size) {
    for (uintptr_t step = 0x10000; step < 0x70000000; step += 0x10000)
        if (void* p = VirtualAlloc(reinterpret_cast<void*>((uintptr_t(target) + 0x2000000 + step) & ~uintptr_t(0xFFFF)), size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))
            return static_cast<uint8_t*>(p);
    return nullptr;
}

inline bool WriteCode(uint8_t* at, const std::vector<uint8_t>& expected, const std::vector<uint8_t>& code) {
    if (expected.size() != code.size() || std::memcmp(at, expected.data(), expected.size()) != 0) return false;
    DWORD old = 0;
    if (!VirtualProtect(at, code.size(), PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(at, code.data(), code.size());
    VirtualProtect(at, code.size(), old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, code.size());
    return true;
}

// Make Solid, "Fast"/"Accurate" voxel fill (RVA 0x743140). Each scan line stores a triangle's id into
// grid[(ny*z + y)*nx + x] for x0..x1 taken from ray hits, with no bounds check; a hit with a NaN or
// far-away x writes outside the grid. The stub clamps x0..x1 to the row and skips impossible hits.
inline bool PatchMakeSolidFill(uint8_t* base) {
    uint8_t* site = base + 0x7434F6;   // cvttss2si r8d, xmm0
    uint8_t* resume = base + 0x7434FB; // cmp ebx, r8d
    uint8_t* next = base + 0x743534;   // next hit pair
    uint8_t* stub = AllocateNear(site, 0x1000);
    if (!stub) return false;
    Assembler a(stub);
    a.bytes({0xF3, 0x44, 0x0F, 0x2C, 0xC0});                             // cvttss2si r8d, xmm0
    a.bytes({0x44, 0x3B, 0x77, 0x1C}).jump({0x0F, 0x83}, next);          // cmp r14d, [rdi+1Ch] (ny); jae next
    a.bytes({0x44, 0x3B, 0x7F, 0x20}).jump({0x0F, 0x83}, next);          // cmp r15d, [rdi+20h] (nz); jae next
    a.bytes({0x81, 0xFB, 0x00, 0x00, 0x00, 0x80}).jump({0x0F, 0x84}, next);        // cmp ebx, 80000000h; je next
    a.bytes({0x41, 0x81, 0xF8, 0x00, 0x00, 0x00, 0x80}).jump({0x0F, 0x84}, next);  // cmp r8d, 80000000h; je next
    a.bytes({0x85, 0xDB, 0x79, 0x02, 0x31, 0xDB});                       // test ebx,ebx; jns +2; xor ebx,ebx
    a.bytes({0x8B, 0x47, 0x18, 0xFF, 0xC8});                             // mov eax,[rdi+18h] (nx); dec eax
    a.bytes({0x41, 0x3B, 0xC0, 0x7D, 0x03, 0x44, 0x8B, 0xC0});           // cmp eax,r8d; jge +3; mov r8d,eax
    a.jump({0xE9}, resume);
    std::memcpy(stub, a.code().data(), a.code().size());
    DWORD old = 0;
    if (!VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &old)) return false;
    return WriteCode(site, {0xF3, 0x44, 0x0F, 0x2C, 0xC0}, Assembler(site).jump({0xE9}, stub).code());
}

// Starting a tool first accepts the one still open, then asks the next open tool a question. When none
// is left Meshmixer follows an empty pointer: key 1 after Make Solid, for one. The stub goes on to
// where Meshmixer goes when there is nothing more to ask.
inline bool PatchNoToolLeft(uint8_t* base) {
    struct Site { uint32_t at, none; std::vector<uint8_t> rest; };
    const std::vector<uint8_t> ask = {0x48, 0x8B, 0x01};                 // mov rax, [rcx]
    const std::vector<uint8_t> finish = {0x0F, 0x28, 0x44, 0x24, 0x30};  // movaps xmm0, [rsp+30h]: Accept and Cancel
    const Site kSites[] = {{0x79DA87, 0x79DB51, ask}, {0x7A4BE7, 0x7A4BF0, ask}, {0x7A5154, 0x7A515D, ask},
                           {0x7A4941, 0x7A49AC, finish}, {0x7A4F3A, 0x7A4FA5, finish}};
    bool ok = true;
    for (const Site& s : kSites) {
        uint8_t* site = base + s.at;
        uint8_t* stub = AllocateNear(site, 0x1000);
        if (!stub) return false;
        Assembler a(stub);
        a.bytes({0x48, 0x8B, 0x08})                 // mov rcx, [rax]
            .bytes({0x48, 0x85, 0xC9})              // test rcx, rcx
            .jump({0x0F, 0x84}, base + s.none)      // jz none
            .bytes(s.rest)
            .jump({0xE9}, site + 3 + s.rest.size());
        std::memcpy(stub, a.code().data(), a.code().size());
        DWORD old = 0;
        if (!VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &old)) return false;
        FlushInstructionCache(GetCurrentProcess(), stub, a.code().size());
        Assembler jump(site);
        jump.jump({0xE9}, stub).bytes(std::vector<uint8_t>(s.rest.size() - 2, 0x90));
        std::vector<uint8_t> was = {0x48, 0x8B, 0x08};
        was.insert(was.end(), s.rest.begin(), s.rest.end());
        ok &= WriteCode(site, was, jump.code());
    }
    return ok;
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

}  // namespace core
