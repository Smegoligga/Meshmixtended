// Compares our encoder byte for byte with Autodesk's own mm-api encoder, and checks the parsers.
#include <cstdio>
#include <memory>
#include <random>
#include "../src/core/fast_stl.hpp"
#include "../src/core/selection.hpp"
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
    // Collapsed triangles are left out, and points only they used with them.
    const auto stl = [](const std::vector<std::vector<float>>& triangles) {
        Bytes b(84); const uint32_t n = uint32_t(triangles.size()); std::memcpy(&b[80], &n, 4);
        for (const auto& t : triangles) { b.resize(b.size() + 12); const auto* p = reinterpret_cast<const uint8_t*>(t.data()); b.insert(b.end(), p, p + 36); b.resize(b.size() + 2); }
        return b;
    };
    const std::vector<std::vector<float>> solid{{0,0,0, 0,1,0, 1,0,0}, {0,0,0, 1,0,0, 0,0,1}, {1,0,0, 0,1,0, 0,0,1}, {0,1,0, 0,0,0, 0,0,1}};
    auto extra = solid; extra.insert(extra.begin(), {9,9,9, 9,9,9, 0,1,0}); extra.push_back({1,0,0, 0,0,1, 1,0,0});
    core::IndexedMesh plain, cleaned;
    const Bytes one = stl(solid), other = stl(extra), none = stl({{1,1,1, 1,1,1, 2,2,2}});
    CHECK(core::ReadBinaryStl(one.data(), one.size(), plain) == core::StlVerdict::Ok && plain.points.size() == 12 && plain.corners.size() == 12);
    CHECK(core::ReadBinaryStl(other.data(), other.size(), cleaned) == core::StlVerdict::Ok && cleaned.points.size() == 12 && cleaned.corners.size() == 12);
    bool same = true;
    for (size_t i = 0; i < 12; ++i) for (size_t k = 0; k < 3; ++k) same &= plain.points[size_t(plain.corners[i]) * 3 + k] == cleaned.points[size_t(cleaned.corners[i]) * 3 + k];
    CHECK(same);
    CHECK(core::ReadBinaryStl(none.data(), none.size(), cleaned) == core::StlVerdict::NotBinary);
    // A selection that touches itself at one corner is opened up there, and nothing else changes.
    {
        const int size = 6;  // a flat sheet of 6 x 6 squares, two triangles each
        std::vector<core::Corners> sheet;
        const auto at = [](int x, int y) { return y * (size + 1) + x; };
        for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
            sheet.push_back({at(x, y), at(x + 1, y), at(x + 1, y + 1)});
            sheet.push_back({at(x, y), at(x + 1, y + 1), at(x, y + 1)});
        }
        const auto squares = [](std::vector<std::pair<int, int>> list) {
            std::vector<int> out;
            for (const auto& [x, y] : list) { out.push_back((y * size + x) * 2); out.push_back((y * size + x) * 2 + 1); }
            std::sort(out.begin(), out.end());
            return out;
        };
        const auto fixed = [&](const std::vector<core::Corners>& mesh, const std::vector<int>& from) {
            core::PinchFix fix(mesh, from);
            const bool changed = fix.run();
            const auto after = changed ? fix.selection() : from;
            CHECK(!changed || (after != from && !after.empty()));
            core::PinchFix again(mesh, after);
            if (changed) CHECK(!again.run());
            return after;
        };
        std::vector<int> everything(sheet.size());
        for (size_t i = 0; i < everything.size(); ++i) everything[i] = int(i);
        CHECK(fixed(sheet, everything) == everything);
        CHECK(fixed(sheet, {}).empty());
        const auto block = squares({{1, 1}, {2, 1}, {1, 2}, {2, 2}});
        CHECK(fixed(sheet, block) == block);
        const auto apart = squares({{1, 2}, {2, 1}});  // two patches that only share a corner: Extrude can do these
        CHECK(fixed(sheet, apart) == apart);
        const auto ring = squares({{1, 1}, {2, 1}, {3, 1}, {1, 2}, {3, 2}, {1, 3}, {2, 3}});  // comes back to its own corner
        const auto closed = fixed(sheet, ring);
        CHECK(closed.size() > ring.size() && closed.size() <= ring.size() + 6 && std::includes(closed.begin(), closed.end(), ring.begin(), ring.end()));
        auto holed = sheet;  // two holes that touch at one corner of the surface
        for (const int t : squares({{2, 2}, {3, 3}})) holed[size_t(t)] = {-1, -1, -1};
        std::vector<int> all;
        for (size_t i = 0; i < holed.size(); ++i) if (holed[i][0] >= 0) all.push_back(int(i));
        CHECK(fixed(holed, all) == all);  // the whole surface stays as it is
        const auto ending = squares({{0, 1}, {1, 1}, {2, 1}, {0, 2}, {1, 2}, {2, 2}, {0, 3}, {1, 3}, {2, 3}});  // three rows in from the edge
        const auto inside = fixed(sheet, ending);
        CHECK(!inside.empty() && std::includes(ending.begin(), ending.end(), inside.begin(), inside.end()));
        for (const int i : inside) for (const int p : sheet[size_t(i)]) CHECK(p % (size + 1) != 0);
        CHECK(fixed(sheet, squares({{0, 0}})) == squares({{0, 0}}));  // nothing would be left, so it stays
        std::mt19937 random(7);
        for (int round = 0; round < 400; ++round) {
            std::vector<int> any;
            for (const int t : round % 2 ? all : everything) if (random() % 4) any.push_back(t);
            fixed(round % 2 ? holed : sheet, any);
        }
    }
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
