#pragma once
// Key combinations and the list of everything Meshmixer 3.5 binds. No Qt or Win32 here.
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace core {

struct Combo {
    enum : uint8_t { Ctrl = 1, Alt = 2, Shift = 4 };
    uint8_t mods = 0;
    int vk = 0;  // 0 = unbound
    auto operator<=>(const Combo&) const = default;
};

struct KeyName { std::string_view name; int vk; };
// Punctuation is by its US/UK key position name; '`' and '#' differ between the two layouts.
inline constexpr KeyName kKeyNames[] = {
    {"Esc", 0x1B}, {"Enter", 0x0D}, {"Space", 0x20}, {"Tab", 0x09}, {"Backspace", 0x08}, {"Del", 0x2E}, {"Ins", 0x2D}, {"Home", 0x24}, {"End", 0x23},
    {"PgUp", 0x21}, {"PgDown", 0x22}, {"Left", 0x25}, {"Up", 0x26}, {"Right", 0x27}, {"Down", 0x28}, {"[", 0xDB}, {"]", 0xDD}, {",", 0xBC}, {".", 0xBE},
    {"-", 0xBD}, {"=", 0xBB}, {"/", 0xBF}, {"\\", 0xDC}, {";", 0xBA}, {"'", 0xDE}, {"`", 0xC0}, {"#", 0xDF},
};

inline std::string FormatCombo(Combo c) {
    if (!c.vk) return "none";
    std::string s;
    if (c.mods & Combo::Ctrl) s += "Ctrl+";
    if (c.mods & Combo::Alt) s += "Alt+";
    if (c.mods & Combo::Shift) s += "Shift+";
    if ((c.vk >= 'A' && c.vk <= 'Z') || (c.vk >= '0' && c.vk <= '9')) return s + char(c.vk);
    if (c.vk >= 0x70 && c.vk <= 0x87) return s + "F" + std::to_string(c.vk - 0x6F);
    for (const auto& k : kKeyNames) if (k.vk == c.vk) return s + std::string(k.name);
    return "none";
}
inline bool ParseCombo(std::string_view text, Combo& out) {
    out = {};
    if (text == "none" || text == "-") return true;
    for (const auto& [name, bit] : {std::pair{std::string_view("Ctrl+"), Combo::Ctrl}, {std::string_view("Alt+"), Combo::Alt}, {std::string_view("Shift+"), Combo::Shift}})
        if (text.starts_with(name)) { out.mods |= bit; text.remove_prefix(name.size()); }
    if (text.size() == 1 && ((text[0] >= 'A' && text[0] <= 'Z') || (text[0] >= '0' && text[0] <= '9'))) { out.vk = text[0]; return true; }
    if (text.size() >= 2 && text[0] == 'F') {
        int n = 0;
        for (char c : text.substr(1)) { if (c < '0' || c > '9') return false; n = n * 10 + c - '0'; if (n > 24) return false; }
        if (n >= 1) { out.vk = 0x6F + n; return true; }
        return false;
    }
    for (const auto& k : kKeyNames) if (k.name == text) { out.vk = k.vk; return true; }
    return false;
}
// QKeySequence's first key (Qt::Key | modifiers). Shifted symbols come as the symbol itself.
inline Combo FromQt(int key) {
    Combo c;
    const auto k = uint32_t(key);
    if (k & 0x04000000) c.mods |= Combo::Ctrl;
    if (k & 0x08000000) c.mods |= Combo::Alt;
    if (k & 0x02000000) c.mods |= Combo::Shift;
    const uint32_t code = k & 0x01FFFFFF;
    if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9')) c.vk = int(code);
    else if (code >= 0x01000030 && code <= 0x01000047) c.vk = int(code - 0x01000030 + 0x70);
    else {
        static constexpr std::pair<uint32_t, int> special[] = {
            {0x01000000, 0x1B}, {0x01000004, 0x0D}, {0x01000005, 0x0D}, {0x20, 0x20}, {0x01000001, 0x09}, {0x01000002, 0x09}, {0x01000003, 0x08}, {0x01000007, 0x2E}, {0x01000006, 0x2D},
            {0x01000010, 0x24}, {0x01000011, 0x23}, {0x01000016, 0x21}, {0x01000017, 0x22}, {0x01000012, 0x25}, {0x01000013, 0x26}, {0x01000014, 0x27}, {0x01000015, 0x28},
            {'[', 0xDB}, {'{', 0xDB}, {']', 0xDD}, {'}', 0xDD}, {',', 0xBC}, {'<', 0xBC}, {'.', 0xBE}, {'>', 0xBE}, {'-', 0xBD}, {'_', 0xBD}, {'=', 0xBB}, {'+', 0xBB}, {'/', 0xBF}, {'?', 0xBF},
            {'\\', 0xDC}, {'|', 0xDC}, {';', 0xBA}, {':', 0xBA}, {'\'', 0xDE}, {'@', 0xDE}, {'`', 0xC0}, {'~', 0xC0}, {'#', 0xDF}, {'!', '1'}, {'"', '2'}, {'$', '4'}, {'%', '5'}, {'^', '6'}, {'&', '7'}, {'*', '8'}, {'(', '9'}, {')', '0'}};
        for (const auto& [q, vk] : special) if (q == code) c.vk = vk;
    }
    return c;
}

struct Builtin { std::string_view group, label, combo; };
// From Meshmixer's own hotkey sheet and menus. One row per key: a key does different things per tool.
inline constexpr Builtin kBuiltins[] = {
    {"File", "Open", "Ctrl+O"}, {"File", "Save", "Ctrl+S"}, {"File", "Save As", "Ctrl+Shift+S"}, {"File", "Export", "Ctrl+E"}, {"File", "3D Print", "Ctrl+P"}, {"File", "Preferences", "Alt+T"},
    {"Actions", "Undo", "Ctrl+Z"}, {"Actions", "Undo (second key)", "Alt+Left"}, {"Actions", "Redo", "Ctrl+Y"}, {"Actions", "Redo (second key)", "Alt+Right"},
    {"Actions", "Undo, skipping tools", "Alt+Shift+Left"}, {"Actions", "Redo, skipping tools", "Alt+Shift+Right"}, {"Actions", "Copy", "Ctrl+C"}, {"Actions", "Set as target", "`"}, {"Actions", "Clear target", "Shift+`"},
    {"View", "Hotbox (hold)", "Space"}, {"View", "Recenter at cursor", "C"}, {"View", "Previous view", "Shift+9"}, {"View", "Next view", "Shift+0"}, {"View", "Show wireframe", "W"},
    {"View", "Toggle visibility", "Ctrl+V"}, {"View", "Show all", "Ctrl+Shift+V"}, {"View", "Object browser", "Ctrl+Shift+O"}, {"View", "Show boundaries", "Ctrl+Shift+B"}, {"View", "Show printer bed", "Ctrl+Shift+P"},
    {"Tools", "Select", "S"}, {"Tools", "Transform  /  adaptive on-off in brushes, Remesh, Reduce", "T"}, {"Tools", "Soft Transform", "Shift+T"}, {"Tools", "Surface brush", "2"}, {"Tools", "Volume brush", "3"}, {"Tools", "Stamp", "4"},
    {"Tools", "Align", "N"}, {"Tools", "Separate shells", "Shift+Y"}, {"Tools", "Accept", "Enter"}, {"Tools", "Accept (second key)  /  attract on-off in brushes", "A"}, {"Tools", "Cancel", "Esc"},
    {"Tools", "Main button of the open tool (Update, Repair All...)", "Q"}, {"Tools", "Tool help", "F1"},
    {"Selection", "Select all", "Ctrl+A"}, {"Selection", "Expand to connected", "E"}, {"Selection", "Expand to groups  /  preserve groups on-off in tools", "G"}, {"Selection", "Expand ring", "Shift+,"}, {"Selection", "Contract ring", "Shift+."},
    {"Selection", "Invert selection  /  Inspector", "I"}, {"Selection", "Invert connected", "Shift+I"}, {"Selection", "Optimise boundary  /  Overhangs", "O"}, {"Selection", "Create face group", "Ctrl+G"}, {"Selection", "Clear face group", "Ctrl+Shift+G"},
    {"Selection edits", "Extrude  /  density -10 in Remesh, Reduce", "D"}, {"Selection edits", "Extract", "Shift+D"}, {"Selection edits", "Offset", "Ctrl+D"}, {"Selection edits", "Discard", "X"},
    {"Selection edits", "Erase & Fill  /  density +10 in Remesh, Reduce", "F"}, {"Selection edits", "Smooth boundary  /  hold boundary on-off in brushes", "B"}, {"Selection edits", "Remesh  /  refinement on-off in brushes", "R"}, {"Selection edits", "Reduce", "Shift+R"},
    {"Brushes", "Brush size down", "["}, {"Brushes", "Brush size up", "]"}, {"Brushes", "Symmetry on-off", "Shift+S"},
};

struct Binding {
    enum class Kind { Key, MenuAction, ModAction };
    Kind kind = Kind::Key;
    std::string group, label, id;
    Combo standard, current;
    int modIndex = 0;  // ModAction: line in [Actions]
};

class Keymap {
public:
    std::vector<Binding> rows;

    void Add(Binding b) { b.current = b.standard; rows.push_back(std::move(b)); }
    void AddBuiltins() {
        for (const auto& b : kBuiltins) {
            Binding row;
            row.group = b.group;
            row.label = b.label;
            row.id = "key:" + std::string(b.combo);
            ParseCombo(b.combo, row.standard);
            Add(std::move(row));
        }
    }
    // Gives `row` the combination; whichever row had it becomes unbound. Returns that row or -1.
    int Bind(size_t row, Combo combo) {
        int lost = -1;
        if (combo.vk)
            for (size_t i = 0; i < rows.size(); ++i)
                if (i != row && rows[i].current == combo) { rows[i].current = {}; lost = int(i); }
        rows[row].current = combo;
        return lost;
    }
    void ResetAll() { for (auto& r : rows) r.current = r.standard; }

    struct Decision { enum { Pass, Swallow, Send, Run } what = Pass; Combo combo; size_t row = 0; };
    Decision Press(Combo pressed) const {
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].current == pressed) {
                if (rows[i].kind != Binding::Kind::Key) return {Decision::Run, {}, i};
                if (rows[i].current == rows[i].standard) return {};
                return {Decision::Send, rows[i].standard, i};
            }
        for (const auto& r : rows) if (r.kind == Binding::Kind::Key && r.standard == pressed) return {Decision::Swallow, {}, 0};  // moved or unbound
        return {};
    }
    std::string Save() const {
        std::string out;
        for (const auto& r : rows) if (r.current != r.standard) out += r.id + "=>" + FormatCombo(r.current) + "\n";
        return out;
    }
    void Load(std::string_view text) {
        std::map<std::string, Combo, std::less<>> saved;
        while (!text.empty()) {
            const size_t end = text.find('\n');
            std::string_view line = text.substr(0, end);
            text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
            if (line.ends_with('\r')) line.remove_suffix(1);
            const size_t at = line.rfind("=>");
            Combo c;
            if (at != std::string_view::npos && ParseCombo(line.substr(at + 2), c)) saved[std::string(line.substr(0, at))] = c;
        }
        for (auto& r : rows) if (const auto it = saved.find(r.id); it != saved.end()) r.current = it->second;
    }
};

}  // namespace core
