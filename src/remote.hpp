#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>

#include <atomic>
#include <stdexcept>
#include <string>

#include "protocol.hpp"

namespace mm {

struct RemoteError : std::runtime_error { using std::runtime_error::runtime_error; };

// Control port of the window being talked to. Set by the worker thread before each job.
inline std::atomic<uint16_t> g_port = kMeshmixerPort;

class Remote {
public:
    explicit Remote(DWORD timeoutMs) : timeoutMs_(timeoutMs) {
        socket_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (socket_ == INVALID_SOCKET) throw RemoteError("Could not create a socket.");
        const BOOL exclusive = TRUE;
        setsockopt(socket_, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof exclusive);
        const sockaddr_in local = Loopback(kReplyPort);
        if (bind(socket_, reinterpret_cast<const sockaddr*>(&local), sizeof local) != 0) {
            closesocket(socket_);
            throw RemoteError("Port 45023 is in use by another program.");
        }
    }
    ~Remote() { closesocket(socket_); }
    Remote(const Remote&) = delete;
    Remote& operator=(const Remote&) = delete;

    Reply Send(const Bytes& command, CommandType type, DWORD timeoutMs = 0) {
        const bool typed = type == CommandType::Scene || type == CommandType::Select || type == CommandType::GenericQuery;
        std::optional<Reply> reply;
        Exchange(command, timeoutMs, [&](size_t size) {
            reply = ParseReply(buffer_.data(), size, type);
            return reply && (!typed || reply->subtype == RequestSubtype(command));
        });
        return *reply;
    }
    std::vector<std::optional<ParamValue>> Get(const std::vector<std::string>& params) {
        std::vector<std::optional<ParamValue>> values;
        Exchange(GetParams(params), 0, [&](size_t size) { values = ParseParams(buffer_.data(), size, params.size()); return !values.empty(); });
        return values;
    }

private:
    template <class Accept> void Exchange(const Bytes& command, DWORD timeoutMs, Accept accept) {
        Drain();
        const sockaddr_in to = Loopback(g_port);
        if (sendto(socket_, reinterpret_cast<const char*>(command.data()), int(command.size()), 0,
                   reinterpret_cast<const sockaddr*>(&to), sizeof to) != int(command.size()))
            throw RemoteError("Could not reach the Meshmixtended window.");
        const ULONGLONG deadline = GetTickCount64() + (timeoutMs ? timeoutMs : timeoutMs_);
        for (;;) {
            const ULONGLONG now = GetTickCount64();
            if (now >= deadline) throw RemoteError("Meshmixtended is still busy with something.");
            const DWORD left = DWORD(deadline - now);
            setsockopt(socket_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&left), sizeof left);
            sockaddr_in from{};
            int fromSize = sizeof from;
            const int got = recvfrom(socket_, reinterpret_cast<char*>(buffer_.data()), int(buffer_.size()), 0, reinterpret_cast<sockaddr*>(&from), &fromSize);
            if (got == SOCKET_ERROR) {
                if (WSAGetLastError() == WSAECONNRESET) throw RemoteError("The control port is closed.");
                if (WSAGetLastError() == WSAETIMEDOUT) continue;
                throw RemoteError("Lost the connection to the Meshmixtended window.");
            }
            if (from.sin_port != to.sin_port) continue;  // a late answer from another window
            if (accept(size_t(got))) return;
        }
    }
    void Drain() {  // late replies to a request that timed out
        u_long waiting = 0;
        while (ioctlsocket(socket_, FIONREAD, &waiting) == 0 && waiting > 0)
            if (recv(socket_, reinterpret_cast<char*>(buffer_.data()), int(buffer_.size()), 0) == SOCKET_ERROR) return;
    }
    static sockaddr_in Loopback(uint16_t port) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        return a;
    }
    SOCKET socket_ = INVALID_SOCKET;
    DWORD timeoutMs_;
    Bytes buffer_ = Bytes(65536);
};

// Process that has a control port open, or 0 if nobody does.
inline DWORD PortOwner(uint16_t port) {
    DWORD size = 0;
    std::vector<uint8_t> data;
    while (GetExtendedUdpTable(data.data(), &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0) == ERROR_INSUFFICIENT_BUFFER) data.resize(size);
    if (data.size() < sizeof(DWORD)) return 0;
    const auto* table = reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(data.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i)
        if (ntohs(uint16_t(table->table[i].dwLocalPort)) == port) return table->table[i].dwOwningPid;
    return 0;
}

}  // namespace mm
