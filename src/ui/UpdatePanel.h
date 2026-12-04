#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <functional>
#include <string>

namespace tb {

struct Theme;

namespace ui {

// "Check for updates" panel: shows the running version, asks the GitHub API for
// the latest release and offers to open its download page.
// onDownload(url, fileName) starts the background download; the panel closes
// straight after, so progress is shown by the caller (main window title bar).
void ShowUpdatePanel(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                     std::function<void(const std::wstring&, const std::wstring&)> onDownload = {});

} // namespace ui
} // namespace tb
