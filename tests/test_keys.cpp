#include <cstdio>
#include "../src/core/keys.hpp"
using namespace core; int fails = 0, n = 0;
#define CHECK(x) do { ++n; if (!(x)) { ++fails; std::printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
Combo C(const char* s) { Combo c; CHECK(ParseCombo(s, c)); return c; }
int main() {
    Keymap m; m.AddBuiltins();
    for (size_t i = 0; i < m.rows.size(); ++i) {
        CHECK(m.rows[i].standard.vk); CHECK(FormatCombo(m.rows[i].standard) == m.rows[i].id.substr(4));
        for (size_t j = 0; j < i; ++j) CHECK(m.rows[i].standard != m.rows[j].standard);
    }
    auto row = [&](const char* k) { for (size_t i = 0; i < m.rows.size(); ++i) if (m.rows[i].id == std::string("key:") + k) return i; return size_t(999); };
    CHECK(m.Press(C("D")).what == Keymap::Decision::Pass); CHECK(m.Press(C("Ctrl+Alt+K")).what == Keymap::Decision::Pass);
    CHECK(m.Bind(row("D"), C("Q")) == int(row("Q")));                       // steals Q
    auto d = m.Press(C("Q")); CHECK(d.what == Keymap::Decision::Send && d.combo == C("D"));
    CHECK(m.Press(C("D")).what == Keymap::Decision::Swallow);               // old key no longer extrudes
    CHECK(!m.rows[row("Q")].current.vk);
    m.Bind(row("X"), {}); CHECK(m.Press(C("X")).what == Keymap::Decision::Swallow);
    std::string s = m.Save(); Keymap k; k.AddBuiltins(); k.Load(s + "garbage\nkey:Z=>Nope\r\n"); CHECK(k.Save() == s); CHECK(k.Press(C("Q")).combo == C("D"));
    m.ResetAll(); CHECK(m.Save().empty()); CHECK(m.Press(C("D")).what == Keymap::Decision::Pass);
    Combo c; CHECK(!ParseCombo("Ctrl+", c)); CHECK(!ParseCombo("F25", c)); CHECK(!ParseCombo("", c)); CHECK(!ParseCombo("d", c));
    CHECK(FromQt(0x04000000 | 0x02000000 | 'S') == C("Ctrl+Shift+S")); CHECK(FromQt(0x01000035) == C("F6")); CHECK(FromQt(0x02000000 | '<') == C("Shift+,")); CHECK(FromQt(0x01000004) == C("Enter")); CHECK(!FromQt(0x01000020).vk);
    std::printf("%d key checks, %d failures\n", n, fails); return fails != 0;
}
