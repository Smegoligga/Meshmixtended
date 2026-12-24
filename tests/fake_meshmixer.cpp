// Stand-in for meshmixer.exe: a window plus the control port, decoding with Autodesk's own mm-api code.
#include <winsock2.h>
#include <windows.h>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#define private public
#include "StoredCommands.h"
#undef private
using C = mm::StoredCommands;
struct P { int type; float f; int i; };
static std::map<std::string, P> Params(const std::string& t) {
    if (t == "extrude") return {{"offset", {0, 0.5f, 0}}, {"harden", {0, 0, 0}}, {"density", {0, 0.5f, 0}}, {"endType", {1, 0, 0}}, {"directionType", {1, 0, 0}}};
    if (t == "extract") return {{"offset", {0, 0.5f, 0}}, {"endType", {1, 0, 0}}, {"directionType", {1, 0, 0}}};
    if (t == "offset") return {{"offset", {0, 0.5f, 0}}, {"offsetWorld", {0, 5, 0}}};
    return {};
}
int main(int argc, char** argv) {
    std::ofstream log("C:\\fake.log", std::ios::app);
    log << "start args=" << argc - 1; for (int i = 1; i < argc; ++i) log << " [" << argv[i] << "]"; log << std::endl;
    WNDCLASSA c{}; c.lpfnWndProc = DefWindowProcA; c.lpszClassName = "fake"; RegisterClassA(&c);
    HWND h = CreateWindowA("fake", "Fake Meshmixer", WS_OVERLAPPEDWINDOW, 40, 40, 400, 300, 0, 0, 0, 0); ShowWindow(h, SW_SHOW); SetForegroundWindow(h);
    WSADATA w; WSAStartup(0x202, &w);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(0xAFCF); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bool deaf = GetEnvironmentVariableA("FAKE_DEAF", nullptr, 0) > 0;
    if (!deaf) bind(s, (sockaddr*)&a, sizeof a);
    u_long nb = 1; ioctlsocket(s, FIONBIO, &nb);
    std::string tool; std::map<std::string, P> params; bool selected = false, zoomed = false; std::vector<unsigned char> buf(65536);
    for (;;) {
        MSG m; while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
        if (IsZoomed(h) && !zoomed) { zoomed = true; log << "maximised" << std::endl; }
        if (GetFileAttributesA("C:\\fake.crash") != INVALID_FILE_ATTRIBUTES) { DeleteFileA("C:\\fake.crash"); TerminateProcess(GetCurrentProcess(), 0xC0000005); }
        if (GetFileAttributesA("C:\\fake.quit") != INVALID_FILE_ATTRIBUTES) { DeleteFileA("C:\\fake.quit"); return 0; }
        if (std::ifstream in("C:\\fake.do"); in) {
            std::string verb, x; int v = 0; in >> verb >> x >> v; in.close(); DeleteFileA("C:\\fake.do");
            if (verb == "open") { tool = x; params = Params(x); } else if (verb == "user") params[x].i = v; else if (verb == "close") { tool.clear(); params.clear(); }
            log << "USER " << verb << " " << x << " " << v << std::endl;
        }
        sockaddr_in from; int fl = sizeof from; int n = deaf ? -1 : recvfrom(s, (char*)buf.data(), 65536, 0, (sockaddr*)&from, &fl);
        if (n <= 0) { Sleep(5); continue; }
        auto cmd = std::make_unique<C>(); std::vector<unsigned char> in(buf.begin(), buf.begin() + n); rms::BinarySerializer ser; ser.setBuffer(in); cmd->Restore(ser);
        for (auto& k : cmd->m_vCommands) {
            if (k.eType == C::BeginToolCommand) { tool = k.c.toolctrl.name; params = Params(tool); log << "begin " << tool << std::endl; }
            else if (k.eType == C::CompleteToolCommand) { log << k.c.toolctrl.name << " tool=" << tool << std::endl; tool.clear(); params.clear(); }
            else if (k.eType == C::ToolParameterCommand) {
                auto& p = k.c.toolparam; auto& r = k.r.toolparam; std::string name = p.name;
                auto it = params.find(name); r.OK = it != params.end(); strcpy(r.name, p.name); r.eType = p.eType; r.v.i = 0;
                if (p.eType == C::ToolParam_Get) { if (r.OK) { r.eType = C::ToolParamType(10 + it->second.type); if (it->second.type) r.v.i = it->second.i; else r.v.f = it->second.f; } }
                else { if (r.OK) r.OK = it->second.type == p.eType; if (r.OK) { if (p.eType) it->second.i = p.v.i; else it->second.f = p.v.f; }
                    log << "set " << name; if (p.eType) log << " i=" << p.v.i; else log << " f=" << p.v.f; log << " ok=" << r.OK << std::endl; }
            } else if (k.eType == C::GenericQueryCommand) {
                k.r.generic_query.OK = 1; k.r.generic_query.p = k.c.generic_query.p; k.r.generic_query.vList.nElements = 0;
                k.r.generic_query.p.x *= k.c.generic_query.eType == C::ToolManager_ScalarToScene ? 0.1f : 10.0f;
            } else if (k.eType == C::SceneCommand) {
                auto& q = k.c.scene; std::string text(q.str.data, q.str.nSize); k.r.scene.OK = 1; k.r.scene.str.nSize = 0; k.r.scene.nObjectIDs.nElements = 0;
                if (q.eType == C::ListObjects) { k.r.scene.nObjectIDs.append(4); k.r.scene.nObjectIDs.append(9); log << "list" << std::endl; }
                else if (q.eType == C::ExportMixFile) { bool fail = GetEnvironmentVariableA("FAKE_NOEXPORT", nullptr, 0) > 0; if (!fail) std::ofstream(text, std::ios::binary) << "mix"; log << "export " << text << std::endl; }
                else if (q.eType == C::OpenMixFile) log << "open " << text << " exists=" << (GetFileAttributesA(text.c_str()) != INVALID_FILE_ATTRIBUTES) << std::endl;
                else if (q.eType == C::CompactMeshObject) log << "compact " << q.nObjectIDs.data[0] << std::endl;
            } else if (k.eType == C::SelectCommand) {
                auto& q = k.c.select; k.r.select.OK = 1; k.r.select.vGroups.nElements = 0;
                if (q.eType == C::SelectAll) { selected = true; log << "select all" << std::endl; }
                else if (q.eType == C::HasValidSelection) { k.r.select.OK = selected; log << "has selection=" << selected << std::endl; }
                else log << "select " << q.str << std::endl;
            }
        }
        rms::BinarySerializer out; cmd->Store_Results(out);
        sockaddr_in back = a; back.sin_port = htons(0xAFDF); sendto(s, (char*)out.buffer().data(), (int)out.buffer().size(), 0, (sockaddr*)&back, sizeof back);
    }
}
