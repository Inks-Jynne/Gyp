#pragma once
#include <windows.h>

#include <string>

#include "core/Types.h"

namespace tb::ui {

// Values collected by the "编辑快捷方式" dialog.
struct ItemEditValues {
    std::wstring name;
    std::wstring target;
    std::wstring workDir;
    std::wstring args;
    std::wstring iconPath;
    bool runAsAdmin = false;
};

// Modal shortcut editor. Returns true when the user pressed 确定.
bool EditShortcutDialog(HWND owner, const Item& item, ItemEditValues& values);

// One page of app-wide options; the caller applies the values and persists them.
struct SettingsValues {
    int themeMode = 0;  // 0 = system, 1 = light, 2 = dark
    bool autoStart = false;
    bool hideAfterLaunch = true;
    std::wstring hotkey = L"Alt+Q";
    bool hotkeyEnabled = true;
    int style = 0;    // 0 = 经典, 1 = 弥散玻璃
    int opacity = 100;  // window opacity in percent
    ShortcutIconSize shortcutIconSize = ShortcutIconSize::Standard;
    bool autoInstallUpdate = true;  // install + restart once the download completes
    bool openUpdate = false;  // the user asked for the update panel
};

bool SettingsDialog(HWND owner, SettingsValues& values);

// Applies the window alpha without touching the rest of the styling.
void ApplyWindowOpacity(HWND window, int percent);

// Shell file/folder pickers, shared by the editors.
std::wstring PickPath(HWND owner, bool folders, const wchar_t* title, const wchar_t* filter);
std::wstring PickIconPath(HWND owner);

// Modal label (category name) editor. Returns true when the user pressed 确定.
bool EditLabelDialog(HWND owner, const std::wstring& current, std::wstring& value);

} // namespace tb::ui
