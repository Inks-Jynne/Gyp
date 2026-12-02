#include "AutoStart.h"

#include "core/AppPaths.h"

#include <windows.h>

namespace tb {
namespace {

constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kValueName = L"Gyp";

std::wstring AutoStartCommand() {
    return L"\"" + paths::ExePath() + L"\" --silent";
}

} // namespace

bool IsAutoStartEnabled() {
    HKEY key = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t value[2048] = {};
    DWORD size = sizeof(value);
    DWORD type = 0;
    const LONG result = ::RegQueryValueExW(key, kValueName, nullptr, &type,
                                           reinterpret_cast<LPBYTE>(value), &size);
    ::RegCloseKey(key);
    return result == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && value[0] != L'\0';
}

bool SetAutoStart(bool enable) {
    HKEY key = nullptr;
    if (::RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                          nullptr) != ERROR_SUCCESS) {
        return false;
    }
    bool ok = true;
    if (enable) {
        const std::wstring command = AutoStartCommand();
        ok = ::RegSetValueExW(key, kValueName, 0, REG_SZ,
                              reinterpret_cast<const BYTE*>(command.c_str()),
                              static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    } else {
        const LONG result = ::RegDeleteValueW(key, kValueName);
        ok = result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
    }
    ::RegCloseKey(key);
    return ok;
}

} // namespace tb
