#include "Dialogs.h"

#include <commctrl.h>
#include <uxtheme.h>

namespace tb::dlg {
namespace {

int RunDialog(HWND owner, const std::wstring& title, const std::wstring& text,
              PCWSTR icon, const TASKDIALOG_BUTTON* buttons, UINT buttonCount, int defaultButton) {
    TASKDIALOGCONFIG config{};
    config.cbSize = sizeof(config);
    config.hwndParent = owner;
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
    config.pszWindowTitle = title.c_str();
    config.pszMainIcon = icon;
    config.pszContent = text.c_str();
    config.pButtons = buttons;
    config.cButtons = buttonCount;
    config.nDefaultButton = defaultButton;

    int pressed = 0;
    const HRESULT hr = ::TaskDialogIndirect(&config, &pressed, nullptr, nullptr);
    if (FAILED(hr)) {
        // Extremely old systems: fall back to a plain message box.
        const int result = ::MessageBoxW(owner, text.c_str(), title.c_str(),
                                         MB_OKCANCEL | MB_ICONINFORMATION);
        return result == IDOK ? 1 : 0;
    }
    return pressed;
}

} // namespace

void Info(HWND owner, const std::wstring& title, const std::wstring& text) {
    const TASKDIALOG_BUTTON button{100, L"\u786e\u5b9a"}; // 确定
    RunDialog(owner, title, text, TD_INFORMATION_ICON, &button, 1, 100);
}

void Error(HWND owner, const std::wstring& title, const std::wstring& text) {
    const TASKDIALOG_BUTTON button{100, L"\u786e\u5b9a"};
    RunDialog(owner, title, text, TD_ERROR_ICON, &button, 1, 100);
}

bool Confirm(HWND owner, const std::wstring& title, const std::wstring& text,
             const std::wstring& okText) {
    const TASKDIALOG_BUTTON buttons[2] = {{100, okText.c_str()}, {101, L"\u53d6\u6d88"}}; // 取消
    return RunDialog(owner, title, text, TD_WARNING_ICON, buttons, 2, 100) == 100;
}

int TwoButtons(HWND owner, const std::wstring& title, const std::wstring& text,
               const std::wstring& firstText, const std::wstring& secondText) {
    const TASKDIALOG_BUTTON buttons[2] = {{100, firstText.c_str()}, {101, secondText.c_str()}};
    return RunDialog(owner, title, text, TD_WARNING_ICON, buttons, 2, 100) == 100 ? 1 : 0;
}

} // namespace tb::dlg
