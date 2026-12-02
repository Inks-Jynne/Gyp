#pragma once
#include <windows.h>
#include <dwrite.h>

#include <string>

#include "ui/Theme.h"

namespace tb::ui {

// A small, app-styled "about" panel. Drawn with Direct2D in the current theme so
// it matches the window instead of the system dialog look, and it never plays a
// system sound.
void ShowAboutBox(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                  const std::wstring& body);

} // namespace tb::ui
