#pragma once
#include <windows.h>
#include <shellapi.h>

#include <iterator>
#include <string>

namespace tb {

class TrayIcon {
public:
    ~TrayIcon();

    bool Add(HWND window, UINT callbackMessage, HICON icon, const std::wstring& tooltip);
    void Remove();
    void SetTooltip(const std::wstring& tooltip);
    void ShowBalloon(const std::wstring& title, const std::wstring& text);

    bool IsAdded() const { return added_; }

private:
    NOTIFYICONDATAW data_{};
    bool added_ = false;
};

} // namespace tb
