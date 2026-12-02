#pragma once
#include <windows.h>
#include <dwrite.h>

#include "ui/EditDialogs.h"
#include "ui/Theme.h"

namespace tb::ui {

// Themed replacement for the system settings dialog: drawn with Direct2D in the
// current theme. Returns true when the user pressed 确定; the caller applies and
// persists `values`.
bool ShowSettingsPanel(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                       SettingsValues& values);

} // namespace tb::ui
