#pragma once
#include <windows.h>
#include <dwrite.h>

#include <string>
#include <vector>

#include "ui/Theme.h"

namespace tb::ui {

// One row of the popup. Children turn the row into an expandable section
// (used by "移动到" for the category list) so the menu stays a single window.
struct MenuEntry {
    std::wstring label;
    std::wstring accel;   // right-aligned hint, e.g. F2
    UINT_PTR id = 0;
    bool enabled = true;
    bool danger = false;
    bool separator = false;
    bool checked = false;
    std::vector<MenuEntry> children;
};

// Draws and runs a themed popup at screenPt, blocking until it is dismissed.
// Returns the chosen entry id, or 0 when the user clicked away or pressed Esc.
UINT_PTR ShowPopupMenu(HWND owner, POINT screenPt, const Theme& theme, float scale,
                       IDWriteFactory* dwrite, std::vector<MenuEntry> entries);

// Dismisses a menu that is still on screen (used when the app is summoned again).
void ClosePopupMenu();
bool PopupMenuOpen();

} // namespace tb::ui
