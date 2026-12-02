#pragma once
namespace tb {

// HKCU\...\Run entry, no administrator rights needed (F-25).
bool IsAutoStartEnabled();
bool SetAutoStart(bool enable);

} // namespace tb
