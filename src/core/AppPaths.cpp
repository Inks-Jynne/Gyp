#include "AppPaths.h"
#include "Utf.h"

#include <windows.h>
#include <shlobj.h>

#include <string>

namespace tb::paths {
namespace {

std::wstring Join(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    std::wstring out = a;
    if (out.back() != L'\\' && out.back() != L'/') out.push_back(L'\\');
    out += b;
    return out;
}

std::wstring ResolveDataDir() {
    // Test hook: lets the unit tests point the store at a scratch directory.
    wchar_t env[32768] = {};
    const DWORD envLen = ::GetEnvironmentVariableW(L"GYP_DATA_DIR", env, static_cast<DWORD>(std::size(env)));
    if (envLen > 0 && envLen < std::size(env)) return std::wstring(env, envLen);

    const std::wstring exeDir = ExeDir();
    const std::wstring portable = Join(exeDir, L"data");
    if (DirExists(portable)) return portable;

    PWSTR roaming = nullptr;
    std::wstring dir;
    std::wstring roamingRoot;
    if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming)) && roaming) {
        roamingRoot = roaming;
        dir = Join(roamingRoot, L"Gyp");
    }
    if (roaming) ::CoTaskMemFree(roaming);
    if (dir.empty()) dir = portable;

    // One-time carry-over from the working title the app shipped under before
    // it was renamed to Gyp, so an existing library is not lost.
    if (!roamingRoot.empty() && !DirExists(dir)) {
        const std::wstring legacy = Join(roamingRoot, L"TableBox");
        if (DirExists(legacy)) {
            ::MoveFileExW(legacy.c_str(), dir.c_str(), MOVEFILE_COPY_ALLOWED);
        }
    }
    return dir;
}

} // namespace

std::wstring ExePath() {
    std::wstring buffer(32768, L'\0');
    for (;;) {
        const DWORD n = ::GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (n == 0) return std::wstring();
        if (n < buffer.size() - 1) {
            buffer.resize(n);
            return buffer;
        }
        buffer.resize(buffer.size() * 2);
    }
}

std::wstring ExeDir() {
    const std::wstring exe = ExePath();
    const size_t slash = exe.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : exe.substr(0, slash);
}

bool DirExists(const std::wstring& path) {
    if (path.empty()) return false;
    const DWORD attr = ::GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool FileExists(const std::wstring& path) {
    if (path.empty()) return false;
    const DWORD attr = ::GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool TargetExists(const std::wstring& path) {
    if (path.empty()) return false;
    return ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool IsPortable() {
    static const bool portable = DirExists(Join(ExeDir(), L"data"));
    return portable;
}

std::wstring DataDir() {
    static const std::wstring dir = ResolveDataDir();
    return dir;
}

std::wstring JsonPath() { return Join(DataDir(), L"data.json"); }
std::wstring LinksDir() { return Join(DataDir(), L"links"); }
std::wstring IconsDir() { return Join(DataDir(), L"icons"); }

std::wstring ItemLinkPath(const std::wstring& itemId) {
    return Join(LinksDir(), itemId + L".lnk");
}

std::wstring IconCachePath(const std::wstring& itemId, int px) {
    // "v2" invalidates caches written while shell bitmaps were decoded as
    // premultiplied alpha (those PNGs carried white anti-alias fringes).
    return Join(IconsDir(), itemId + L"@" + ToWide(px) + L".v2.png");
}

bool EnsureDir(const std::wstring& dir) {
    if (dir.empty()) return false;
    if (DirExists(dir)) return true;
    return ::CreateDirectoryW(dir.c_str(), nullptr) != FALSE || ::GetLastError() == ERROR_ALREADY_EXISTS;
}

bool EnsureDataDirs() {
    return EnsureDir(DataDir()) && EnsureDir(LinksDir()) && EnsureDir(IconsDir());
}

} // namespace tb::paths
