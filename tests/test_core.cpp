// Compares our encoder byte for byte with Autodesk's own mm-api encoder, and checks the parsers.
#include <cstdio>
#include <memory>
#include "../src/default_config.hpp"
#include "../src/macro.hpp"
#include "StoredCommands.h"
int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)
template <class F> mm::Bytes Ref(F f) { auto c = std::make_unique<mm::StoredCommands>(); f(*c); rms::BinarySerializer s; c->Store(s); return s.buffer(); }
#define SAME(ours, call) CHECK((ours) == Ref([&](mm::StoredCommands& c) { c.call; }))
int main() {
    using namespace mm;
    SAME(BeginTool("extrude"), AppendBeginToolCommand("extrude"));
    SAME(CompleteTool(true), AppendCompleteToolCommand("accept"));
    SAME(CompleteTool(false), AppendCompleteToolCommand("cancel"));
    SAME(SetParam("offset", -10.5f), AppendToolParameterCommand("offset", -10.5f));
    SAME(SetParam("endType", 1), AppendToolParameterCommand("endType", 1));
    SAME(SetParam("harden", true), AppendToolParameterCommand("harden", true));
    SAME(GetParam("endType"), AppendGetToolParameterCommand("endType"));
    SAME(Scene(SceneType::OpenMix, "C:/a b/x.mix"), AppendSceneCommand_OpenMixFile("C:/a b/x.mix"));
    SAME(Scene(SceneType::ExportMix, "C:/x.mix"), AppendSceneCommand_ExportMixFile("C:/x.mix"));
    SAME(Scene(SceneType::ListObjects), AppendSceneCommand_ListObjects());
    SAME(Scene(SceneType::CompactMesh, {}, {7}), AppendSceneCommand_CompactMesh(7));
    SAME(Select(SelectType::All), AppendSelectCommand_All());
    SAME(Select(SelectType::Utility, "optimizeBoundary"), AppendSelectUtilityCommand("optimizeBoundary"));
    SAME(Select(SelectType::HasValidSelection), AppendSelectCommand_HasValidSelection());

    SAME(ConvertScalar(QueryType::ScalarToScene, -10.0f), AppendQueryCommand_ConvertScalarToScene(-10.0f));
    SAME(ConvertScalar(QueryType::ScalarToWorld, 2.5f), AppendQueryCommand_ConvertScalarToWorld(2.5f));
    Bytes two = GetParam("endType"), tail = GetParam("offset");
    two[0] = 2;
    two.insert(two.end(), tail.begin() + 4, tail.end());
    CHECK(GetParams({std::string("endType"), std::string("offset")}) == two);
    SAME(ToolButton("update"), AppendToolUtilityCommand("update"));
    // Truncated or hostile replies must be rejected, never read out of bounds.
    Writer w(CommandType::Scene); w.put<int32_t>(5); w.put<int32_t>(1); w.put<uint32_t>(0); w.put<uint32_t>(2); w.put<uint32_t>(8); w.put<int32_t>(3); w.put<int32_t>(9); w.zeros(12);
    const auto good = ParseReply(w.bytes.data(), w.bytes.size(), CommandType::Scene);
    CHECK(good && good->ok && good->objects == (std::vector<int32_t>{3, 9}));
    for (size_t n = 0; n < 36; ++n) { Bytes cut(w.bytes.begin(), w.bytes.begin() + n); CHECK(!ParseReply(cut.data(), n, CommandType::Scene)); }
    Bytes huge = w.bytes; huge[20] = 0xFF; huge[21] = 0xFF; huge[22] = 0xFF; CHECK(!ParseReply(huge.data(), huge.size(), CommandType::Scene));
    CHECK(!ParseReply(w.bytes.data(), w.bytes.size(), CommandType::Select));

    Hotkey k;
    CHECK(ParseHotkey("F6", k) && k.key == 0x75 && !k.ctrl);
    CHECK(ParseHotkey("Ctrl+Shift+e", k) && k.key == 'E' && k.ctrl && k.shift);
    CHECK(ParseHotkey("-", k) && k.key == 0);
    CHECK(!ParseHotkey("F25", k)); CHECK(!ParseHotkey("Ctrl", k)); CHECK(!ParseHotkey("A+B", k)); CHECK(!ParseHotkey("", k));
    ParamValue v;
    CHECK(ParseValue("-10.0", v) && std::get<float>(v) == -10.0f);
    CHECK(ParseValue("10", v) && std::get<int32_t>(v) == 10);
    CHECK(!ParseValue("10mm", v)); CHECK(!ParseValue("1.5x", v));
    ToolValue t;
    CHECK(ParseToolValue("-10mm", t) && t.millimetres && std::get<float>(t.value) == -10.0f && FormatToolValue(t) == "-10mm");
    CHECK(!ParseToolValue("mm", t)); CHECK(!ParseToolValue("tenmm", t));
    for (const char* text : {"3", "1.0", "0.1", "true", "-2.75mm"}) { ToolValue u; CHECK(ParseToolValue(text, t) && ParseToolValue(FormatToolValue(t), u) && u == t); }
    Action a; std::string e;
    CHECK(!ParseAction("F6", "no bar", a, e)); CHECK(!ParseAction("F6", "x | begin", a, e)); CHECK(!ParseAction("F6", "x | explode all", a, e)); CHECK(!ParseAction("F6", "x | ;;", a, e));
    // Every shipped action must parse.
    bool in = false; int actions = 0;
    for (auto line : Split(kDefaultConfig, '\n')) {
        if (line.front() == '[') { in = line == "[Actions]"; continue; }
        if (!in || line.front() == ';') continue;
        const size_t eq = line.find('=');
        ++actions; CHECK(ParseAction(line.substr(0, eq), line.substr(eq + 1), a, e));
    }
    CHECK(actions == 11);
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
