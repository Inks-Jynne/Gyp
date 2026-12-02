#pragma once
#include <string>
#include <windows.h>

namespace tb {

struct HotkeySpec {
    UINT modifiers = 0;  // MOD_* flags (MOD_NOREPEAT added on registration)
    UINT virtualKey = 0;
    bool valid = false;
};

// "Alt+Q", "Ctrl+Shift+Space", "Win+F2"
HotkeySpec ParseHotkey(const std::wstring& text);
std::wstring DescribeHotkey(const HotkeySpec& spec);

} // namespace tb
