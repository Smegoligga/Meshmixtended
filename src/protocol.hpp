#pragma once
// Client side of Meshmixer's built-in remote-control protocol (UDP, 127.0.0.1).
// Wire layout and numbering follow build/StoredCommands.h/.cpp in github.com/meshmixer/mm-api.
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace mm {

inline constexpr uint16_t kMeshmixerPort = 0xAFCF;
inline constexpr uint16_t kReplyPort = 0xAFDF;

enum class CommandType : int32_t { BeginTool = 3, CompleteTool = 4, ToolParameter = 5, Scene = 6, Select = 7, GenericQuery = 12 };
enum class SceneType : int32_t { OpenMix = 2, ExportMix = 3, ListObjects = 5, ListSelected = 6, SelectObjects = 7, CompactMesh = 33 };
enum class SelectType : int32_t { All = 0, Utility = 12, HasValidSelection = 14 };
enum class ParamType : int32_t { Float = 0, Int = 1, Bool = 2, Get = 9, GetFloat = 10, GetInt = 11, GetBool = 12, GetVec3 = 13, GetMat3 = 14, Utility = 20 };
enum class QueryType : int32_t { ScalarToWorld = 1, ScalarToScene = 2 };

using ParamValue = std::variant<bool, int32_t, float>;
using Bytes = std::vector<uint8_t>;

inline constexpr size_t kNameBytes = 32;
inline constexpr size_t kMaxPathBytes = 4000;  // Meshmixer copies paths into a 4096-byte buffer

class Writer {
public:
    explicit Writer(CommandType type) { put<int32_t>(1); put(type); }
    template <class T> void put(T value) {
        const auto* p = reinterpret_cast<const uint8_t*>(&value);
        bytes.insert(bytes.end(), p, p + sizeof(T));
    }
    void name(std::string_view text) {
        put<uint32_t>(kNameBytes);
        for (size_t i = 0; i < kNameBytes; ++i) bytes.push_back(i < text.size() && i + 1 < kNameBytes ? uint8_t(text[i]) : 0);
    }
    void zeros(int count) { for (int i = 0; i < count; ++i) put(0.0f); }
    Bytes bytes;
};

inline Bytes BeginTool(std::string_view tool) { Writer w(CommandType::BeginTool); w.name(tool); return w.bytes; }
inline Bytes CompleteTool(bool accept) { Writer w(CommandType::CompleteTool); w.name(accept ? "accept" : "cancel"); return w.bytes; }

inline Bytes SetParam(std::string_view param, const ParamValue& value) {
    Writer w(CommandType::ToolParameter);
    w.name(param);
    if (const auto* f = std::get_if<float>(&value)) { w.put(ParamType::Float); w.put(*f); }
    else if (const auto* i = std::get_if<int32_t>(&value)) { w.put(ParamType::Int); w.put(*i); }
    else { w.put(ParamType::Bool); w.put<int32_t>(std::get<bool>(value) ? 1 : 0); }
    return w.bytes;
}
inline Bytes GetParam(std::string_view param) {
    Writer w(CommandType::ToolParameter);
    w.name(param); w.put(ParamType::Get); w.put<int32_t>(0);
    return w.bytes;
}
// Asks for many parameters in one round trip.
inline Bytes GetParams(const std::vector<std::string>& params) {
    Writer w(CommandType::ToolParameter);
    const auto count = int32_t(params.size());
    std::memcpy(w.bytes.data(), &count, sizeof count);
    bool first = true;
    for (const auto& param : params) {
        if (!first) w.put(CommandType::ToolParameter);
        first = false;
        w.name(param); w.put(ParamType::Get); w.put<int32_t>(0);
    }
    return w.bytes;
}
// Runs a tool's own button, such as "update" in Make Solid.
inline Bytes ToolButton(std::string_view command) {
    Writer w(CommandType::ToolParameter);
    w.name(command); w.put(ParamType::Utility); w.put<int32_t>(0);
    return w.bytes;
}
inline Bytes Scene(SceneType type, std::string_view path = {}, const std::vector<int32_t>& objects = {}) {
    Writer w(CommandType::Scene);
    w.put(type);
    w.put<uint32_t>(uint32_t(path.size()));
    if (!path.empty()) { w.put<uint32_t>(uint32_t(path.size())); w.bytes.insert(w.bytes.end(), path.begin(), path.end()); }
    w.put<uint32_t>(uint32_t(objects.size()));
    if (!objects.empty()) { w.put<uint32_t>(uint32_t(objects.size() * 4)); for (int32_t id : objects) w.put(id); }
    w.zeros(12);
    return w.bytes;
}
inline Bytes Select(SelectType type, std::string_view utility = {}) {
    Writer w(CommandType::Select);
    w.put(type); w.zeros(7); w.put<int32_t>(0); w.name(utility); w.put<uint32_t>(0);
    return w.bytes;
}

inline Bytes ConvertScalar(QueryType type, float value) {
    Writer w(CommandType::GenericQuery);
    w.put(type); w.put<int32_t>(0); w.put(value); w.zeros(2); w.put<uint32_t>(0);
    return w.bytes;
}

// The scene/select/query type inside a request; its reply repeats it.
inline int32_t RequestSubtype(const Bytes& command) {
    int32_t out = 0;
    std::memcpy(&out, command.data() + 8, sizeof out);
    return out;
}

struct Reply {
    CommandType type{};
    bool ok = true;
    std::vector<int32_t> objects;
    int32_t subtype = 0;  // echoed scene/select/query type
    std::optional<ParamValue> value;  // from GetParam, or the converted scalar
};

class Reader {
public:
    Reader(const uint8_t* data, size_t size) : p_(data), left_(size) {}
    template <class T> bool get(T& out) {
        if (left_ < sizeof(T)) return false;
        std::memcpy(&out, p_, sizeof(T));
        p_ += sizeof(T); left_ -= sizeof(T);
        return true;
    }
    bool block(size_t expected, const uint8_t*& out) {
        uint32_t size = 0;
        if (!get(size) || size != expected || left_ < size) return false;
        out = p_; p_ += size; left_ -= size;
        return true;
    }
private:
    const uint8_t* p_;
    size_t left_;
};

// Returns nothing if the datagram is not a well-formed reply to one command of the expected type.
inline std::optional<Reply> ParseReply(const uint8_t* data, size_t size, CommandType expected) {
    Reader r(data, size);
    int32_t count = 0, type = 0, ok = 0, subtype = 0;
    if (!r.get(count) || count != 1 || !r.get(type) || type != int32_t(expected)) return std::nullopt;
    Reply reply{expected, true, {}, 0, {}};
    float number = 0;
    int32_t integer = 0;
    const uint8_t* raw = nullptr;
    switch (expected) {
        case CommandType::BeginTool:
        case CommandType::CompleteTool: return reply;
        case CommandType::ToolParameter:
            if (!r.get(ok) || !r.block(kNameBytes, raw) || !r.get(subtype)) return std::nullopt;
            if (subtype == int32_t(ParamType::GetFloat)) { if (!r.get(number)) return std::nullopt; reply.value = number; }
            else if (subtype == int32_t(ParamType::GetInt)) { if (!r.get(integer)) return std::nullopt; reply.value = integer; }
            else if (subtype == int32_t(ParamType::GetBool)) { if (!r.get(integer)) return std::nullopt; reply.value = integer != 0; }
            break;
        case CommandType::GenericQuery:
            if (!r.get(subtype) || !r.get(ok) || !r.get(number)) return std::nullopt;
            reply.value = number;
            break;
        case CommandType::Scene: {
            uint32_t text = 0, n = 0;
            if (!r.get(subtype) || !r.get(ok) || !r.get(text) || text > 4096) return std::nullopt;
            if (text && !r.block(text, raw)) return std::nullopt;
            if (!r.get(n) || n > 4096) return std::nullopt;
            if (n) {
                if (!r.block(size_t(n) * 4, raw)) return std::nullopt;
                reply.objects.resize(n);
                std::memcpy(reply.objects.data(), raw, size_t(n) * 4);
            }
            break;
        }
        case CommandType::Select:
            if (!r.get(subtype) || !r.get(ok)) return std::nullopt;
            break;
    }
    reply.ok = ok != 0;
    reply.subtype = subtype;
    return reply;
}

// Reply to GetParams: one entry per name, empty where the open tool has no such parameter. An empty
// result means the datagram was not a well-formed reply to `count` requests.
inline std::vector<std::optional<ParamValue>> ParseParams(const uint8_t* data, size_t size, size_t count) {
    Reader r(data, size);
    int32_t n = 0;
    if (!r.get(n) || n != int32_t(count)) return {};
    std::vector<std::optional<ParamValue>> out(count);
    for (auto& value : out) {
        int32_t type = 0, ok = 0, kind = 0, integer = 0;
        const uint8_t* raw = nullptr;
        if (!r.get(type) || type != int32_t(CommandType::ToolParameter) || !r.get(ok) || !r.block(kNameBytes, raw) || !r.get(kind)) return {};
        if (kind == int32_t(ParamType::GetVec3)) { float v[3]; if (!r.get(v)) return {}; }
        else if (kind == int32_t(ParamType::GetMat3)) { if (!r.block(36, raw)) return {}; }
        else if (kind == int32_t(ParamType::GetFloat)) { float f = 0; if (!r.get(f)) return {}; if (ok) value = f; }
        else { if (!r.get(integer)) return {}; if (ok && kind == int32_t(ParamType::GetInt)) value = integer; if (ok && kind == int32_t(ParamType::GetBool)) value = integer != 0; }
    }
    return out;
}

}  // namespace mm
