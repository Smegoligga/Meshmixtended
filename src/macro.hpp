#pragma once
// Parses the [Actions] section: "Key = Name | step; step; step"
#include <algorithm>
#include <charconv>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "protocol.hpp"

namespace mm {

enum class StepKind { RequireSelection, CancelIfTool, SelectAll, SelectUtility, Begin, Set, Accept, Cancel, Compact, Reopen, Snapshot };

struct Step { StepKind kind; std::string name; ParamValue value = false; };

struct Hotkey { bool ctrl = false, alt = false, shift = false; int key = 0; };  // key = Windows virtual-key code, 0 = menu only

struct Action { Hotkey hotkey; std::string keyText, name; std::vector<Step> steps; };

inline std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}
inline std::vector<std::string_view> Split(std::string_view s, char sep) {
    std::vector<std::string_view> out;
    for (;;) {
        const size_t at = s.find(sep);
        if (auto part = Trim(s.substr(0, at)); !part.empty()) out.push_back(part);
        if (at == std::string_view::npos) return out;
        s.remove_prefix(at + 1);
    }
}
inline std::string Lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : char(c); });
    return out;
}

inline bool ParseValue(std::string_view text, ParamValue& out) {
    if (text == "true") { out = true; return true; }
    if (text == "false") { out = false; return true; }
    const char* end = text.data() + text.size();
    if (text.find('.') == std::string_view::npos) {
        int32_t i = 0;
        const auto r = std::from_chars(text.data(), end, i);
        out = i;
        return r.ec == std::errc() && r.ptr == end;
    }
    float f = 0;
    const auto r = std::from_chars(text.data(), end, f);
    out = f;
    return r.ec == std::errc() && r.ptr == end;
}

// A tool value. "-10mm" is a length in millimetres; plain numbers are sent as they are.
struct ToolValue {
    ParamValue value = false;
    bool millimetres = false;
    bool operator==(const ToolValue&) const = default;
};
inline bool ParseToolValue(std::string_view text, ToolValue& out) {
    out = {};
    if (!text.ends_with("mm")) return ParseValue(text, out.value);
    text = Trim(text.substr(0, text.size() - 2));
    float f = 0;
    const auto r = std::from_chars(text.data(), text.data() + text.size(), f);
    out = {f, true};
    return !text.empty() && r.ec == std::errc() && r.ptr == text.data() + text.size();
}
inline std::string FormatToolValue(const ToolValue& v) {
    if (const auto* b = std::get_if<bool>(&v.value)) return *b ? "true" : "false";
    if (const auto* i = std::get_if<int32_t>(&v.value)) return std::to_string(*i);
    char text[64];
    const auto r = std::to_chars(text, text + sizeof text, std::get<float>(v.value), std::chars_format::fixed);
    std::string out(text, r.ptr);
    if (v.millimetres) return out + "mm";
    return out.find('.') == std::string::npos ? out + ".0" : out;  // keep it a decimal when read back
}

inline bool ParseHotkey(std::string_view text, Hotkey& out) {
    out = {};
    if (text == "-") return true;
    for (std::string_view part : Split(text, '+')) {
        const std::string p = Lower(part);
        if (p == "ctrl") out.ctrl = true;
        else if (p == "alt") out.alt = true;
        else if (p == "shift") out.shift = true;
        else if (out.key) return false;
        else if (p.size() == 1 && p[0] >= 'a' && p[0] <= 'z') out.key = p[0] - 32;
        else if (p.size() == 1 && p[0] >= '0' && p[0] <= '9') out.key = p[0];
        else if (p.size() >= 2 && p[0] == 'f') {
            int n = 0;
            const auto r = std::from_chars(p.data() + 1, p.data() + p.size(), n);
            if (r.ec != std::errc() || r.ptr != p.data() + p.size() || n < 1 || n > 24) return false;
            out.key = 0x70 + n - 1;
        } else return false;
    }
    return out.key != 0;
}

inline bool ParseStep(std::string_view text, Step& out, std::string& error) {
    const auto words = Split(text, ' ');
    const std::string all(text);
    const std::string_view verb = words[0];
    auto fail = [&] { error = "Unknown step: " + all; return false; };
    if (words.size() == 1) {
        if (verb == "accept") out = {StepKind::Accept, {}};
        else if (verb == "cancel") out = {StepKind::Cancel, {}};
        else if (verb == "compact") out = {StepKind::Compact, {}};
        else if (verb == "reopen") out = {StepKind::Reopen, {}};
        else if (verb == "snapshot") out = {StepKind::Snapshot, {}};
        else return fail();
        return true;
    }
    if (words.back().size() >= kNameBytes && verb != "set") { error = "Name too long: " + all; return false; }
    if (words.size() == 2) {
        if (verb == "require" && words[1] == "selection") out = {StepKind::RequireSelection, {}};
        else if (verb == "cancel-if") out = {StepKind::CancelIfTool, std::string(words[1])};
        else if (verb == "begin") out = {StepKind::Begin, std::string(words[1])};
        else if (verb == "select" && words[1] == "all") out = {StepKind::SelectAll, {}};
        else if (verb == "select") {
            static constexpr std::string_view known[] = {"selectVisible", "expandToConnected", "expandToGroups", "expandByOneRing",
                                                         "contractByOneRing", "invert", "invertConnected", "optimizeBoundary"};
            if (std::find(std::begin(known), std::end(known), words[1]) == std::end(known)) return fail();
            out = {StepKind::SelectUtility, std::string(words[1])};
        } else return fail();
        return true;
    }
    if (words.size() == 3 && verb == "set" && words[1].size() < kNameBytes) {
        out = {StepKind::Set, std::string(words[1])};
        if (ParseValue(words[2], out.value)) return true;
        error = "Bad value: " + all;
        return false;
    }
    return fail();
}

inline bool ParseAction(std::string_view key, std::string_view text, Action& out, std::string& error) {
    out = {};
    out.keyText = std::string(Trim(key));
    if (!ParseHotkey(out.keyText, out.hotkey)) { error = "Bad hotkey: " + out.keyText; return false; }
    const size_t bar = text.find('|');
    if (bar == std::string_view::npos) { error = "Missing '|' after the action name"; return false; }
    out.name = std::string(Trim(text.substr(0, bar)));
    for (std::string_view part : Split(text.substr(bar + 1), ';')) {
        Step step{};
        if (!ParseStep(part, step, error)) return false;
        out.steps.push_back(std::move(step));
    }
    if (out.name.empty() || out.steps.empty()) { error = "Action needs a name and at least one step"; return false; }
    return true;
}

}  // namespace mm
