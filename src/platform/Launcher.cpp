#include "Launcher.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

namespace tb {
namespace {

std::wstring FormatSystemError(DWORD code) {
    wchar_t* buffer = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                        FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD len = ::FormatMessageW(flags, nullptr, code, 0,
                                       reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::wstring text;
    if (len && buffer) {
        text.assign(buffer, len);
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' '))
            text.pop_back();
    }
    if (buffer) ::LocalFree(buffer);
    if (text.empty()) text = L"\u672a\u77e5\u9519\u8bef"; // 未知错误
    return text;
}

std::wstring FormatErrorCode(DWORD code) {
    std::wstring text = FormatSystemError(code);
    wchar_t tail[64] = {};
    ::swprintf(tail, 64, L" (0x%08X)", code);
    return text + tail;
}

} // namespace

LaunchOutcome LaunchItem(const Item& item, const std::wstring& linkCopyPath, bool asAdmin,
                         std::wstring* errorText) {
    if (errorText) errorText->clear();

    std::wstring file = item.IsLink() ? linkCopyPath : item.target;
    if (file.empty()) {
        if (errorText) *errorText = L"\u6761\u76ee\u6ca1\u6709\u53ef\u6267\u884c\u7684\u76ee\u6807\u3002";
        return LaunchOutcome::Failed;
    }

    // A .lnk already carries its own arguments and working directory.
    const bool ownArgs = !item.IsLink() && !item.args.empty();
    const bool ownDir = !item.IsLink() && !item.workDir.empty();

    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI | SEE_MASK_UNICODE;
    info.lpVerb = (asAdmin || item.runAsAdmin) ? L"runas" : nullptr;
    info.lpFile = file.c_str();
    info.lpParameters = ownArgs ? item.args.c_str() : nullptr;
    info.lpDirectory = ownDir ? item.workDir.c_str() : nullptr;
    info.nShow = SW_SHOWNORMAL;
    info.hwnd = ::GetForegroundWindow();

    if (!::ShellExecuteExW(&info)) {
        const DWORD err = ::GetLastError();
        if (err == ERROR_CANCELLED) return LaunchOutcome::Cancelled; // UAC "No": stay quiet
        if (errorText) *errorText = FormatErrorCode(err);
        return LaunchOutcome::Failed;
    }
    return LaunchOutcome::Ok;
}

bool OpenContainingFolder(const std::wstring& target) {
    if (target.empty()) return false;
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(::SHParseDisplayName(target.c_str(), nullptr, &pidl, 0, nullptr)) || !pidl) {
        return false;
    }
    const HRESULT hr = ::SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
    ::CoTaskMemFree(pidl);
    if (SUCCEEDED(hr)) return true;

    // Folders that cannot be "selected" still open fine.
    const DWORD attr = ::GetFileAttributesW(target.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        return reinterpret_cast<INT_PTR>(::ShellExecuteW(nullptr, L"open", target.c_str(), nullptr,
                                                        nullptr, SW_SHOWNORMAL)) > 32;
    }
    return false;
}

} // namespace tb
