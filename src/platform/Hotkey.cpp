#include "Hotkey.h"

#include <cwchar>
#include <cstdlib>

namespace tb {
namespace {

std::wstring Upper(std::wstring text) {
    if (!text.empty()) ::CharUpperBuffW(text.data(), static_cast<DWORD>(text.size()));
    return text;
}

UINT KeyFromName(const std::wstring& name) {
    const std::wstring key = Upper(name);
    if (key.size() == 1) {
        const wchar_t c = key[0];
        if (c >= L'A' && c <= L'Z') return static_cast<UINT>(c);
        if (c >= L'0' && c <= L'9') return static_cast<UINT>(c);
    }
    if (key.size() >= 2 && key[0] == L'F') {
        const int n = _wtoi(key.c_str() + 1);
        if (n >= 1 && n <= 24) return VK_F1 + static_cast<UINT>(n - 1);
    }
    static const struct {
        const wchar_t* name;
        UINT vk;
    } kNamed[] = {
        {L"SPACE", VK_SPACE},    {L"TAB", VK_TAB},        {L"ENTER", VK_RETURN},
        {L"RETURN", VK_RETURN},  {L"ESC", VK_ESCAPE},     {L"ESCAPE", VK_ESCAPE},
        {L"INSERT", VK_INSERT},  {L"DELETE", VK_DELETE},  {L"DEL", VK_DELETE},
        {L"HOME", VK_HOME},      {L"END", VK_END},        {L"PAGEUP", VK_PRIOR},
        {L"PAGEDOWN", VK_NEXT},  {L"UP", VK_UP},          {L"DOWN", VK_DOWN},
        {L"LEFT", VK_LEFT},      {L"RIGHT", VK_RIGHT},    {L"TILDE", VK_OEM_3},
        {L"MINUS", VK_OEM_MINUS}, {L"PLUS", VK_OEM_PLUS}, {L"LBRACKET", VK_OEM_4},
        {L"RBRACKET", VK_OEM_6}, {L"BACKSLASH", VK_OEM_5}, {L"SEMICOLON", VK_OEM_1},
        {L"QUOTE", VK_OEM_7},    {L"COMMA", VK_OEM_COMMA}, {L"PERIOD", VK_OEM_PERIOD},
        {L"SLASH", VK_OEM_2},
    };
    for (const auto& entry : kNamed) {
        if (key == entry.name) return entry.vk;
    }
    return 0;
}

} // namespace

HotkeySpec ParseHotkey(const std::wstring& text) {
    HotkeySpec spec;
    if (text.empty()) return spec;

    std::wstring current;
    std::wstring lastKeyPart;
    UINT modifiers = 0;
    for (size_t i = 0; i <= text.size(); ++i) {
        const wchar_t c = (i < text.size()) ? text[i] : L'+';
        if (c != L'+') {
            current.push_back(c);
            continue;
        }
        const std::wstring token = current;
        current.clear();
        if (token.empty()) return spec;
        const std::wstring upper = Upper(token);
        if (upper == L"CTRL" || upper == L"CONTROL") modifiers |= MOD_CONTROL;
        else if (upper == L"ALT") modifiers |= MOD_ALT;
        else if (upper == L"SHIFT") modifiers |= MOD_SHIFT;
        else if (upper == L"WIN" || upper == L"WINDOWS") modifiers |= MOD_WIN;
        else lastKeyPart = token;
    }
    if (lastKeyPart.empty()) return spec;
    const UINT vk = KeyFromName(lastKeyPart);
    if (vk == 0) return spec;
    spec.modifiers = modifiers;
    spec.virtualKey = vk;
    spec.valid = true;
    return spec;
}

std::wstring DescribeHotkey(const HotkeySpec& spec) {
    if (!spec.valid) return L"";
    std::wstring text;
    if (spec.modifiers & MOD_CONTROL) text += L"Ctrl+";
    if (spec.modifiers & MOD_ALT) text += L"Alt+";
    if (spec.modifiers & MOD_SHIFT) text += L"Shift+";
    if (spec.modifiers & MOD_WIN) text += L"Win+";

    const UINT vk = spec.virtualKey;
    if (vk >= L'A' && vk <= L'Z') {
        text.push_back(static_cast<wchar_t>(vk));
    } else if (vk >= L'0' && vk <= L'9') {
        text.push_back(static_cast<wchar_t>(vk));
    } else if (vk >= VK_F1 && vk <= VK_F24) {
        text += L"F" + std::to_wstring(vk - VK_F1 + 1);
    } else {
        wchar_t name[64] = {};
        const UINT scan = ::MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        const long long lParam = static_cast<long long>(scan) << 16;
        if (::GetKeyNameTextW(static_cast<LONG>(lParam), name, ARRAYSIZE(name)) > 0) {
            text += name;
        } else {
            text += L"0x" + std::to_wstring(vk);
        }
    }
    return text;
}

} // namespace tb
