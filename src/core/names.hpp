#pragma once
// Shows "Meshmixtended" wherever Meshmixer writes its own name on screen. Only the text handed to a
// window, menu or label changes. Left as they are: the licence and the About window, which say whose
// program this is, and web or file addresses.
#include <string>
#include <string_view>

#include "patch.hpp"
#include "qt.hpp"

namespace core {

inline constexpr std::wstring_view kStockName = L"Meshmixer", kOurName = L"Meshmixtended";

inline bool InsideAddress(std::wstring_view text, size_t at) {
    const size_t after = at + kStockName.size();
    const wchar_t before = at ? text[at - 1] : L' ', next = after < text.size() ? text[after] : L' ';
    const wchar_t second = after + 1 < text.size() ? text[after + 1] : L' ';
    if (before == L'/' || before == L'\\' || before == L'=' || before == L'.' || before == L'_') return true;
    return next == L'/' || next == L'\\' || next == L'_' || (next == L'.' && iswalnum(second));
}

inline std::wstring Renamed(std::wstring text) {
    if (text.find(L"EULA") != std::wstring::npos || text.find(L"License") != std::wstring::npos || text.find(L"About ") != std::wstring::npos ||
        text.find(L"Copyright") != std::wstring::npos || text.find(L'\u00A9') != std::wstring::npos) return text;
    constexpr std::wstring_view kMaker = L"Autodesk ";
    for (size_t at = text.find(kStockName); at != std::wstring::npos; at = text.find(kStockName, at)) {
        if (InsideAddress(text, at)) { at += kStockName.size(); continue; }
        size_t from = at;
        if (at >= kMaker.size() && std::wstring_view(text).substr(at - kMaker.size(), kMaker.size()) == kMaker) from -= kMaker.size();
        text.replace(from, at + kStockName.size() - from, kOurName);
        at = from + kOurName.size();
    }
    return text;
}

// The text to show instead of `given` (a QString), alive for as long as this is.
class Shown {
public:
    explicit Shown(const void* given) : given_(given), text_(Changed(given)) {}
    const void* get() const { return changed_ ? text_.get() : given_; }
private:
    std::wstring Changed(const void* given) {
        std::wstring was = qt::String::Copy(given);
        if (was.find(kStockName) == std::wstring::npos) return {};
        std::wstring now = Renamed(was);
        changed_ = now != was;
        return now;
    }
    const void* given_;
    bool changed_ = false;
    qt::String text_;
};

namespace names {

using One = void* (*)(void*, const void*);
using Two = void* (*)(void*, const void*, void*);
using Three = void* (*)(void*, const void*, void*, int);
using Five = void* (*)(void*, const void*, const void*, const char*, const void*);
using Box = int (*)(void*, const void*, const void*, int, int);
template <int Slot> inline One g_one = nullptr;
template <int Slot> inline Two g_two = nullptr;
template <int Slot> inline Three g_three = nullptr;
template <int Slot> inline Box g_box = nullptr;
inline Five g_menuAction = nullptr;

template <int Slot> void* CallOne(void* self, const void* text) { return g_one<Slot>(self, Shown(text).get()); }
template <int Slot> void* CallTwo(void* self, const void* text, void* parent) { return g_two<Slot>(self, Shown(text).get(), parent); }
template <int Slot> void* CallThree(void* self, const void* text, void* parent, int flags) { return g_three<Slot>(self, Shown(text).get(), parent, flags); }
inline void* CallMenuAction(void* menu, const void* text, const void* receiver, const char* slot, const void* keys) {
    return g_menuAction(menu, Shown(text).get(), receiver, slot, keys);
}
template <int Slot> int CallBox(void* parent, const void* title, const void* text, int buttons, int chosen) {
    return g_box<Slot>(parent, Shown(title).get(), Shown(text).get(), buttons, chosen);
}

template <class F> bool Hook(uint8_t* base, const char* name, F to, F* old) {
    return PatchImport(base, "Qt5Widgets.dll", name, reinterpret_cast<void*>(to), reinterpret_cast<void**>(old));
}

}  // namespace names

inline bool HookNames(uint8_t* base) {
    using namespace names;
    bool ok = true;
#define ONE(slot, symbol) ok &= Hook<One>(base, symbol, &CallOne<slot>, &g_one<slot>)
#define TWO(slot, symbol) ok &= Hook<Two>(base, symbol, &CallTwo<slot>, &g_two<slot>)
#define BOX(slot, symbol) ok &= Hook<Box>(base, symbol, &CallBox<slot>, &g_box<slot>)
    ONE(0, "?setWindowTitle@QWidget@@QEAAXAEBVQString@@@Z");
    ONE(1, "?setWindowTitle@QMessageBox@@QEAAXAEBVQString@@@Z");
    ONE(2, "?setText@QMessageBox@@QEAAXAEBVQString@@@Z");
    ONE(3, "?setText@QLabel@@QEAAXAEBVQString@@@Z");
    ONE(4, "?setText@QAction@@QEAAXAEBVQString@@@Z");
    ONE(5, "?setText@QAbstractButton@@QEAAXAEBVQString@@@Z");
    ONE(6, "?setToolTip@QWidget@@QEAAXAEBVQString@@@Z");
    ONE(7, "?setToolTip@QAction@@QEAAXAEBVQString@@@Z");
    ONE(8, "?setTitle@QGroupBox@@QEAAXAEBVQString@@@Z");
    TWO(0, "??0QAction@@QEAA@AEBVQString@@PEAVQObject@@@Z");
    TWO(1, "??0QCheckBox@@QEAA@AEBVQString@@PEAVQWidget@@@Z");
    TWO(2, "??0QGroupBox@@QEAA@AEBVQString@@PEAVQWidget@@@Z");
    TWO(3, "??0QMenu@@QEAA@AEBVQString@@PEAVQWidget@@@Z");
    TWO(4, "??0QPushButton@@QEAA@AEBVQString@@PEAVQWidget@@@Z");
    ok &= Hook<Three>(base, "??0QLabel@@QEAA@AEBVQString@@PEAVQWidget@@V?$QFlags@W4WindowType@Qt@@@@@Z", &CallThree<0>, &g_three<0>);
    ONE(9, "?addMenu@QMenuBar@@QEAAPEAVQMenu@@AEBVQString@@@Z");
    ok &= Hook<Five>(base, "?addAction@QMenu@@QEAAPEAVQAction@@AEBVQString@@PEBVQObject@@PEBDAEBVQKeySequence@@@Z", &CallMenuAction, &g_menuAction);
    BOX(0, "?warning@QMessageBox@@SA?AW4StandardButton@1@PEAVQWidget@@AEBVQString@@1V?$QFlags@W4StandardButton@QMessageBox@@@@W421@@Z");
    BOX(1, "?critical@QMessageBox@@SA?AW4StandardButton@1@PEAVQWidget@@AEBVQString@@1V?$QFlags@W4StandardButton@QMessageBox@@@@W421@@Z");
    BOX(2, "?question@QMessageBox@@SAHPEAVQWidget@@AEBVQString@@1W4StandardButton@1@2@Z");
#undef ONE
#undef TWO
#undef BOX
    return ok;
}

// What was already on screen when the hooks went in: the main window's title, menus, labels, buttons.
inline int RenameExisting() {
    int count = 0;
    const auto rename = [&count](qt::Object* o, auto& read, auto& write) {
        const std::wstring was = qt::String::Read([&](void* s) { read(o, s); });
        const std::wstring now = was.find(kStockName) == std::wstring::npos ? was : Renamed(was);
        if (now != was) { write(o, qt::String(now).get()); ++count; }
    };
    for (qt::Object* window : qt::TopLevel()) {
        rename(window, qt::g_api->windowTitle, qt::g_api->setWindowTitle);
        for (qt::Object* a : qt::Children(window, qt::g_api->actionMeta)) rename(a, qt::g_api->actionText, qt::g_api->setActionText);
        for (qt::Object* l : qt::Children(window, qt::g_api->labelMeta)) rename(l, qt::g_api->labelTextOf, qt::g_api->labelText);
        for (qt::Object* b : qt::Children(window, qt::g_api->buttonMeta)) rename(b, qt::g_api->buttonText, qt::g_api->setButtonText);
    }
    return count;
}

// The file type list in Open and Save. Meshmixer compares the chosen entry with its own text, so the
// choice is handed back under the stock name.
class ShownFilter {
public:
    ShownFilter(const void* filter, void* selected) : filter_(filter), selected_(selected) {
        if (!selected_) return;
        const std::wstring was = qt::String::Copy(selected_), now = Renamed(was);
        if (now != was) Assign(now);
    }
    ~ShownFilter() {
        if (!selected_) return;
        std::wstring text = qt::String::Copy(selected_);
        const size_t at = text.find(kOurName);
        if (at != std::wstring::npos) Assign(text.replace(at, kOurName.size(), kStockName));
    }
    ShownFilter(const ShownFilter&) = delete;
    ShownFilter& operator=(const ShownFilter&) = delete;
    const void* get() const { return filter_.get(); }
private:
    void Assign(const std::wstring& text) {
        qt::g_api->stringFree(selected_);
        qt::g_api->stringNew(selected_, reinterpret_cast<const wchar_t*>(text.data()), int(text.size()));
    }
    Shown filter_;
    void* selected_;
};

}  // namespace core
