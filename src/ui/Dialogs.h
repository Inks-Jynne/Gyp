#pragma once
#include <windows.h>

#include <string>

namespace tb::dlg {

void Info(HWND owner, const std::wstring& title, const std::wstring& text);
void Error(HWND owner, const std::wstring& title, const std::wstring& text);
bool Confirm(HWND owner, const std::wstring& title, const std::wstring& text,
             const std::wstring& okText);
// Returns 1 for the confirm button, 0 for cancel.
int TwoButtons(HWND owner, const std::wstring& title, const std::wstring& text,
               const std::wstring& firstText, const std::wstring& secondText);

} // namespace tb::dlg
