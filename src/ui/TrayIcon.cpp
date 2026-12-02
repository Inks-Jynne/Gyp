#include "TrayIcon.h"

namespace tb {

TrayIcon::~TrayIcon() { Remove(); }

bool TrayIcon::Add(HWND window, UINT callbackMessage, HICON icon, const std::wstring& tooltip) {
    Remove();
    data_ = NOTIFYICONDATAW{};
    data_.cbSize = sizeof(data_);
    data_.hWnd = window;
    data_.uID = 1;
    data_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data_.uCallbackMessage = callbackMessage;
    data_.hIcon = icon;
    ::lstrcpynW(data_.szTip, tooltip.c_str(), static_cast<int>(std::size(data_.szTip)));
    added_ = ::Shell_NotifyIconW(NIM_ADD, &data_) != FALSE;
    if (added_) {
        // Modern behaviour: WP_* notifications with coordinates in wParam.
        data_.uVersion = NOTIFYICON_VERSION_4;
        ::Shell_NotifyIconW(NIM_SETVERSION, &data_);
    }
    return added_;
}

void TrayIcon::Remove() {
    if (!added_) return;
    ::Shell_NotifyIconW(NIM_DELETE, &data_);
    added_ = false;
}

void TrayIcon::SetTooltip(const std::wstring& tooltip) {
    if (!added_) return;
    ::lstrcpynW(data_.szTip, tooltip.c_str(), static_cast<int>(std::size(data_.szTip)));
    data_.uFlags = NIF_TIP;
    ::Shell_NotifyIconW(NIM_MODIFY, &data_);
}

void TrayIcon::ShowBalloon(const std::wstring& title, const std::wstring& text) {
    if (!added_) return;
    data_.uFlags = NIF_INFO;
    data_.dwInfoFlags = NIIF_INFO;
    ::lstrcpynW(data_.szInfoTitle, title.c_str(), static_cast<int>(std::size(data_.szInfoTitle)));
    ::lstrcpynW(data_.szInfo, text.c_str(), static_cast<int>(std::size(data_.szInfo)));
    data_.uTimeout = 6000;
    ::Shell_NotifyIconW(NIM_MODIFY, &data_);
    data_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
}

} // namespace tb
