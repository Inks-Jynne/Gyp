#pragma once
#include <windows.h>

#include <string>

// Lightweight trace used while validating window behaviour. Inactive unless
// the process was started with GYP_DEBUG=1.
namespace tb::debuglog {

void Init();
bool Enabled();
void Line(const std::wstring& text);
void Message(UINT message, WPARAM wParam, LPARAM lParam);
std::wstring Path();

} // namespace tb::debuglog
