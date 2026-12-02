#include "ShellLink.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <wrl/client.h>

#include <vector>

using Microsoft::WRL::ComPtr;

namespace tb {
namespace {

std::wstring FileNameWithoutExtension(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    std::wstring name = (slash == std::wstring::npos) ? path : path.substr(slash + 1);
    const size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0) name.resize(dot);
    return name;
}

} // namespace

bool ReadShortcut(const std::wstring& lnkPath, LinkInfo& info) {
    info = LinkInfo{};
    if (lnkPath.empty()) return false;

    ComPtr<IShellLinkW> link;
    HRESULT hr = ::CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&link));
    if (FAILED(hr) || !link) return false;

    ComPtr<IPersistFile> persist;
    hr = link.As(&persist);
    if (FAILED(hr) || !persist) return false;

    hr = persist->Load(lnkPath.c_str(), STGM_READ);
    if (FAILED(hr)) return false;

    wchar_t buffer[2048] = {};
    WIN32_FIND_DATAW findData{};
    // SLGP_RAWPATH keeps environment variables unresolved, which is what the
    // launched shortcut itself would use; SLGP_UNCPRIORITY resolves to a real
    // path for "target missing" checks. Prefer the resolved one.
    if (SUCCEEDED(link->GetPath(buffer, ARRAYSIZE(buffer), &findData, SLGP_UNCPRIORITY))) {
        info.target = buffer;
    }
    if (info.target.empty()) {
        if (SUCCEEDED(link->GetPath(buffer, ARRAYSIZE(buffer), &findData, SLGP_RAWPATH))) {
            info.target = buffer;
        }
    }
    if (SUCCEEDED(link->GetArguments(buffer, ARRAYSIZE(buffer)))) info.arguments = buffer;
    if (SUCCEEDED(link->GetWorkingDirectory(buffer, ARRAYSIZE(buffer)))) info.workingDir = buffer;
    int iconIndex = 0;
    if (SUCCEEDED(link->GetIconLocation(buffer, ARRAYSIZE(buffer), &iconIndex))) {
        info.iconPath = buffer;
        info.iconIndex = iconIndex;
    }
    return true;
}

std::wstring DisplayNameOfPath(const std::wstring& path) {
    if (!path.empty()) {
        SHFILEINFOW info{};
        if (::SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_DISPLAYNAME) &&
            info.szDisplayName[0] != L'\0') {
            return info.szDisplayName;
        }
    }
    return FileNameWithoutExtension(path);
}

bool CopyFileTo(const std::wstring& source, const std::wstring& destination) {
    if (source.empty() || destination.empty()) return false;
    if (::CopyFileW(source.c_str(), destination.c_str(), FALSE)) return true;
    // A read-only leftover from a previous run would fail; clear and retry once.
    ::SetFileAttributesW(destination.c_str(), FILE_ATTRIBUTE_NORMAL);
    return ::CopyFileW(source.c_str(), destination.c_str(), FALSE) != FALSE;
}

} // namespace tb
