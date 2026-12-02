#pragma once
#include <string>

namespace tb {

struct LinkInfo {
    std::wstring target;
    std::wstring arguments;
    std::wstring workingDir;
    std::wstring iconPath;
    int iconIndex = 0;
};

// Reads a .lnk through IShellLinkW without calling Resolve() so the shell never
// shows a "locate target" dialog (7.1). Caller must have COM initialised.
bool ReadShortcut(const std::wstring& lnkPath, LinkInfo& info);

// SHGFI_DISPLAYNAME based name for files, folders and .url shortcuts.
std::wstring DisplayNameOfPath(const std::wstring& path);

bool CopyFileTo(const std::wstring& source, const std::wstring& destination);

} // namespace tb
