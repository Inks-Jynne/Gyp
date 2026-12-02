#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <string>
#include <vector>

namespace tb {

struct Theme;

namespace ui {

// Compact, scrollable category list used by 「移动到」. Fits inside the work area
// of the monitor the menu was opened on, filters as you type, and shares one
// selection model between mouse and keyboard.
// Returns the chosen index, or -1 when cancelled.
int ShowCategoryPicker(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                       const std::vector<std::wstring>& names, int currentIndex, POINT screenPt);

} // namespace ui
} // namespace tb
