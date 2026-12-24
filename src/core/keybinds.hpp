#pragma once
// Key remapping for the Meshmixer window and the Keybinds tab in Preferences. GUI thread only.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>

#include "keys.hpp"
#include "qt.hpp"

namespace core {

class Keybinds {
public:
    // runModAction receives the action's position in Meshmixtended.ini's [Actions].
    Keybinds(std::filesystem::path file, std::function<void(int)> runModAction, void (*log)(const std::string&))
        : file_(std::move(file)), runModAction_(std::move(runModAction)), log_(log) { map_.AddBuiltins(); }

    void SetModActions(const std::vector<std::pair<std::string, std::string>>& actions) {  // {combo text, name}
        for (size_t i = 0; i < actions.size(); ++i) {
            Binding b;
            b.kind = Binding::Kind::ModAction;
            b.group = "Meshmixtended";
            b.label = actions[i].second;
            b.id = "mod:" + b.label;
            b.modIndex = int(i);
            ParseCombo(actions[i].first, b.standard);
            map_.Add(std::move(b));
        }
    }
    // Menu and toolbar commands Meshmixer gives no key to.
    void AddMenuActions(qt::Object* mainWindow) {
        static constexpr std::wstring_view covered[] = {L"Undo|Back", L"Redo|Forward", L"Undo (Skip Tools)", L"Redo (Skip Tools)", L"Recenter At Cursor", L"Previous View", L"Next View", L"Show Objects Browser",
            L"Show Boundaries", L"Show Printer Bed", L"Show Wireframe", L"Toggle Visibility", L"Show All", L"Set as Target", L"Clear Target", L"Extrude", L"Extract", L"Offset", L"Discard", L"Remesh", L"Reduce", L"Smooth Boundary",
            L"Soft Transform", L"Optimize Boundary", L"Create Face Group", L"Clear Face Group", L"Create FaceGroup", L"Clear FaceGroup", L"Expand to Connected", L"Expand to Groups", L"Select All", L"Erase/Fill", L"Erase && Fill", L"Exit", L"Tool Help", L"Preferences", L"Open", L"Save", L"Save As", L"Copy"};
        for (qt::Object* action : qt::Children(mainWindow, qt::g_api->actionMeta)) {
            if (qt::g_api->actionSeparator(action)) continue;
            std::wstring text = qt::String::Read([&](void* s) { qt::g_api->actionText(action, s); });
            if (text.empty() || text.size() > 60 || std::find(std::begin(covered), std::end(covered), text) != std::end(covered)) continue;
            const std::string label = Narrow(text), id = "menu:" + label;
            if (label.find(".mix") != std::string::npos || label.find(".stl") != std::string::npos || label.find('\\') != std::string::npos || label.find(':') != std::string::npos) continue;  // recent files
            if (std::any_of(map_.rows.begin(), map_.rows.end(), [&](const Binding& b) { return b.id == id || (b.kind == Binding::Kind::Key && b.label == label); })) continue;
            Binding b;
            b.kind = Binding::Kind::MenuAction;
            b.group = "Other commands";
            b.label = label;
            b.id = id;
            map_.Add(std::move(b));
        }
        mainWindow_ = mainWindow;
    }
    void Load() {
        std::ifstream in(file_, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        map_.Load(text);
    }

    // Called for every message about to be dispatched on the GUI thread.
    void Filter(MSG& msg) {
        if (restore_) { SetKeyboardState(saved_); restore_ = false; }
        const bool down = msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN, up = msg.message == WM_KEYUP || msg.message == WM_SYSKEYUP;
        if (!down && !up) return;
        const int vk = int(msg.wParam);
        if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN || vk <= 0 || vk > 255) return;
        if (up) {
            if (!held_[vk]) return;
            const auto sent = *held_[vk];
            held_[vk].reset();
            if (sent.vk) Rewrite(msg, sent, false);
            else msg.message = WM_NULL;
            return;
        }
        if (held_[vk] && (msg.lParam & (1 << 30))) {  // auto-repeat of a remapped key
            if (held_[vk]->vk) Rewrite(msg, *held_[vk], true);
            else msg.message = WM_NULL;
            return;
        }
        if (qt::g_api->activeModal() || Typing()) return;
        Combo pressed;
        pressed.vk = vk;
        if (GetKeyState(VK_CONTROL) < 0) pressed.mods |= Combo::Ctrl;
        if (GetKeyState(VK_MENU) < 0) pressed.mods |= Combo::Alt;
        if (GetKeyState(VK_SHIFT) < 0) pressed.mods |= Combo::Shift;
        const auto decision = map_.Press(pressed);
        switch (decision.what) {
            case Keymap::Decision::Pass: return;
            case Keymap::Decision::Swallow: held_[vk] = Combo{}; msg.message = WM_NULL; return;
            case Keymap::Decision::Send: held_[vk] = decision.combo; Rewrite(msg, decision.combo, true); return;
            case Keymap::Decision::Run:
                held_[vk] = Combo{};
                msg.message = WM_NULL;
                Run(map_.rows[decision.row]);
        }
    }

    // Adds the tab to Preferences the first time that window is on screen.
    void OfferTab() {
        if (!qt::g_api->activeModal() && !tabHost_) return;
        for (qt::Object* window : qt::TopLevel()) {
            if (!qt::g_api->isVisible(window)) continue;
            for (qt::Object* tabs : qt::Children(window, qt::g_api->tabWidgetMeta)) {
                if (!qt::g_api->isVisible(tabs)) continue;  // Preferences exists, hidden, from the start
                const int count = qt::g_api->tabCount(tabs);
                if (count < 2 || Tab(tabs, 0) != L"General" || Tab(tabs, 1) != L"File") continue;
                if (Tab(tabs, count - 1) != L"Keybinds") BuildTab(tabs);
                return;
            }
        }
    }

private:
    static std::string Narrow(std::wstring_view s) {
        std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr)), '\0');
        WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), int(out.size()), nullptr, nullptr);
        return out;
    }
    static std::wstring Widen(std::string_view s) {
        std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), int(out.size()));
        return out;
    }
    static std::wstring Tab(qt::Object* tabs, int i) { return qt::String::Read([&](void* s) { qt::g_api->tabText(tabs, s, i); }); }
    static bool Typing() {
        const qt::Object* w = qt::g_api->focusWidget();
        if (!w) return false;
        for (const char* type : {"QLineEdit", "QTextEdit", "QPlainTextEdit", "QAbstractSpinBox", "QKeySequenceEdit"}) if (qt::g_api->inherits(w, type)) return true;
        return false;
    }
    // Turns the message into `to`. Qt reads modifiers from this thread's key state, so that is changed
    // for this one message and put back at the next.
    void Rewrite(MSG& msg, Combo to, bool down) {
        GetKeyboardState(saved_);
        BYTE state[256];
        std::copy(std::begin(saved_), std::end(saved_), state);
        const auto set = [&](std::initializer_list<int> keys, bool on) { for (int k : keys) state[k] = BYTE((state[k] & 1) | (on && k == *keys.begin() ? 0x80 : 0)); if (on) state[*(keys.begin() + 1)] |= 0x80; };
        set({VK_CONTROL, VK_LCONTROL, VK_RCONTROL}, to.mods & Combo::Ctrl);
        set({VK_MENU, VK_LMENU, VK_RMENU}, to.mods & Combo::Alt);
        set({VK_SHIFT, VK_LSHIFT, VK_RSHIFT}, to.mods & Combo::Shift);
        state[msg.wParam & 0xFF] &= 1;
        if (down) state[to.vk] |= 0x80;
        restore_ = SetKeyboardState(state);
        const bool alt = to.mods & Combo::Alt;
        msg.message = down ? (alt ? WM_SYSKEYDOWN : WM_KEYDOWN) : (alt ? WM_SYSKEYUP : WM_KEYUP);
        msg.wParam = WPARAM(to.vk);
        const bool extended = to.vk >= VK_PRIOR && to.vk <= VK_DELETE && to.vk != VK_SPACE;
        msg.lParam = LPARAM((UINT(msg.lParam) & 0xC000FFFFu) | (MapVirtualKeyW(UINT(to.vk), MAPVK_VK_TO_VSC) << 16) | (extended ? 1u << 24 : 0) | (alt ? 1u << 29 : 0));
    }
    void Run(const Binding& b) {
        if (b.kind == Binding::Kind::ModAction) { runModAction_(b.modIndex); return; }
        for (qt::Object* action : qt::Children(mainWindow_, qt::g_api->actionMeta))
            if (Narrow(qt::String::Read([&](void* s) { qt::g_api->actionText(action, s); })) == b.label) {
                if (qt::g_api->actionEnabled(action)) qt::g_api->actionActivate(action, 0);
                return;
            }
    }
    void Save() {
        const auto temp = std::filesystem::path(file_.wstring() + L".tmp");
        { std::ofstream out(temp, std::ios::binary | std::ios::trunc); out << map_.Save(); if (!out.flush()) { Say(L"Could not save your keybinds."); return; } }
        std::error_code ec;
        std::filesystem::rename(temp, file_, ec);
        if (ec) Say(L"Could not save your keybinds.");
    }

    void Say(std::wstring_view text) { const qt::String s(text); qt::g_api->labelText(status_, s.get()); }
    void Refresh() {
        for (size_t i = 0; i < items_.size(); ++i) {
            const Binding& b = map_.rows[i];
            qt::SetItemText(items_[i], 1, b.current.vk ? Widen(FormatCombo(b.current)) : L"\u2014");
            qt::SetItemText(items_[i], 2, b.standard.vk ? Widen(FormatCombo(b.standard)) : L"\u2014");
            qt::SetItemText(items_[i], 3, b.current != b.standard ? L"changed" : L"");
        }
    }
    std::optional<size_t> Selected() {
        const auto it = std::find(items_.begin(), items_.end(), qt::g_api->treeCurrent(tree_));
        if (it == items_.end()) { Say(L"Pick a command in the list first."); return std::nullopt; }
        return size_t(it - items_.begin());
    }
    void Change(size_t row, Combo combo) {
        const int lost = map_.Bind(row, combo);
        Refresh();
        std::wstring text = Widen(map_.rows[row].label) + (combo.vk ? L" is now " + Widen(FormatCombo(combo)) + L"." : L" is now unbound.");
        if (lost >= 0) text += L" That key was taken from " + Widen(map_.rows[size_t(lost)].label) + L", which is now unbound.";
        Say(text);
        Save();
    }
    void BuildTab(qt::Object* tabs) {
        using qt::Make, qt::Allocate;
        const auto& q = *qt::g_api;
        constexpr size_t kRoom = 256;  // more than any Qt widget, layout or item here needs
        tabHost_ = tabs;
        qt::Object* page = Make(q.widgetNew(Allocate(kRoom), nullptr, 0));
        qt::Object* column = Make(q.vboxNew(Allocate(kRoom), page));
        search_ = Make(q.lineEditNew(Allocate(kRoom), page));
        { const qt::String s(L"Search commands or keys"); q.placeholder(search_, s.get()); }
        q.boxAddWidget(column, search_, 0, 0);
        tree_ = Make(q.treeNew(Allocate(kRoom), page));
        q.treeColumns(tree_, 4);
        qt::Object* header = q.treeHeader(tree_);
        for (const auto& [i, text] : {std::pair{0, L"Command"}, {1, L"Key"}, {2, L"Default"}, {3, L""}}) qt::SetItemText(header, i, text);
        q.treeColumnWidth(tree_, 0, 420);
        q.treeColumnWidth(tree_, 1, 110);
        q.treeColumnWidth(tree_, 2, 110);
        q.treeRootDecorated(tree_, false);
        q.treeAlternating(tree_, true);
        items_.clear();
        for (const Binding& b : map_.rows) {
            items_.push_back(Make(q.itemNew(Allocate(kRoom), tree_, 0)));
            qt::SetItemText(items_.back(), 0, Widen(b.group + "  \xE2\x80\xBA  " + b.label));
        }
        q.boxAddWidget(column, tree_, 1, 0);
        const auto label = [&](std::wstring_view text) { const qt::String s(text); return Make(q.labelNew(Allocate(kRoom), s.get(), page, 0)); };
        status_ = label(L"Pick a command, click the box, press the new key, then Set.");
        q.boxAddWidget(column, status_, 0, 0);
        qt::Object* line = Make(q.hboxNew(Allocate(kRoom)));
        q.boxAddLayout(column, line, 0);
        keyEdit_ = Make(q.keyEditNew(Allocate(kRoom), page));
        q.boxAddWidget(line, keyEdit_, 1, 0);
        const auto button = [&](std::wstring_view text, std::function<void()> click) {
            const qt::String s(text), css(kButtonStyle);
            qt::Object* b = Make(q.buttonNew(Allocate(kRoom), s.get(), page));
            q.setStyleSheet(b, css.get());
            q.boxAddWidget(line, b, 0, 0);
            qt::Connect(b, q.buttonClicked, q.buttonMeta, page, std::move(click));
        };
        button(L"Set", [this] { SetFromBox(); });
        button(L"Unbind", [this] { if (const auto row = Selected()) Change(*row, {}); });
        button(L"Reset", [this] { if (const auto row = Selected()) Change(*row, map_.rows[*row].standard); });
        button(L"Reset all", [this] { map_.ResetAll(); Refresh(); Say(L"Every key is back to its default."); Save(); });
        qt::Connect(search_, q.lineEditChanged, q.lineEditMeta, page, [this] { Filter(); });
        Refresh();
        const qt::String title(L"Keybinds");
        q.addTab(tabs, page, title.get());
        log_("Keybinds tab added with " + std::to_string(items_.size()) + " commands.");
    }
    void SetFromBox() {
        const auto row = Selected();
        if (!row) return;
        void* sequence = nullptr;
        qt::g_api->keyEditValue(keyEdit_, &sequence);
        const int key = qt::g_api->sequenceAt(&sequence, 0);
        qt::g_api->sequenceFree(&sequence);
        const Combo combo = FromQt(key);
        if (!combo.vk) { Say(key ? L"That key can't be used." : L"Click the box and press the new key first."); return; }
        qt::g_api->keyEditClear(keyEdit_);
        Change(*row, combo);
    }
    void Filter() {
        std::wstring want = qt::String::Read([&](void* s) { qt::g_api->lineEditText(search_, s); });
        CharLowerW(want.data());
        for (size_t i = 0; i < items_.size(); ++i) {
            const Binding& b = map_.rows[i];
            std::wstring text = Widen(b.group + " " + b.label + " " + FormatCombo(b.current));
            CharLowerW(text.data());
            qt::g_api->itemSetHidden(items_[i], !want.empty() && text.find(want) == std::wstring::npos);
        }
    }
    // Like the window's own Done button.
    static constexpr std::wstring_view kButtonStyle =
        L"QPushButton { background: #87837e; color: white; border: 1px solid #6b6763; padding: 5px 14px; }"
        L"QPushButton:hover { background: #98948f; } QPushButton:pressed { background: #6b6763; }";

    Keymap map_;
    std::filesystem::path file_;
    std::function<void(int)> runModAction_;
    void (*log_)(const std::string&);
    qt::Object *mainWindow_ = nullptr, *tabHost_ = nullptr, *search_ = nullptr, *tree_ = nullptr, *status_ = nullptr, *keyEdit_ = nullptr;
    std::vector<qt::Object*> items_;
    std::optional<Combo> held_[256];
    BYTE saved_[256]{};
    bool restore_ = false;
};

}  // namespace core
