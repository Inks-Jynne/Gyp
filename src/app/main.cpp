#include "app/DebugLog.h"
#include "app/Resource.h"
#include "ui/Dialogs.h"
#include "ui/MainWindow.h"

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <windows.h>

namespace {

bool HasSilentFlag() {
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    bool silent = false;
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            if (::lstrcmpiW(argv[i], L"--silent") == 0) silent = true;
        }
        ::LocalFree(argv);
    }
    return silent;
}

HWND FindExistingWindow(int attempts) {
    for (int i = 0; i < attempts; ++i) {
        HWND window = ::FindWindowW(tb::MainWindow::ClassName(), nullptr);
        if (window) return window;
        ::Sleep(50);
    }
    return nullptr;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    tb::debuglog::Init();

    // Single instance: a second launch wakes the running window instead (F-23).
    HANDLE mutex = ::CreateMutexW(nullptr, FALSE, L"Local\\Gyp.SingleInstance");
    if (mutex && ::GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindExistingWindow(60)) {
            tb::debuglog::Line(L"second instance: waking the running window");
            const UINT message = ::RegisterWindowMessageW(L"Gyp.ShowMainWindow");
            ::PostMessageW(existing, message, 0, 0);
            ::SetForegroundWindow(existing);
            ::CloseHandle(mutex);
            return 0;
        }
        tb::debuglog::Line(L"second instance: no window found, starting anyway");
    }

    const HRESULT oleResult = ::OleInitialize(nullptr);

    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES | ICC_BAR_CLASSES;
    ::InitCommonControlsEx(&controls);

    int exitCode = 0;
    {
        tb::MainWindow window;
        if (!window.Create(instance, HasSilentFlag())) {
            tb::debuglog::Line(L"MainWindow::Create failed");
            exitCode = 1;
        } else {
            MSG message{};
            while (::GetMessageW(&message, nullptr, 0, 0) > 0) {
                ::TranslateMessage(&message);
                ::DispatchMessageW(&message);
            }
            exitCode = static_cast<int>(message.wParam);
        }
    }

    if (SUCCEEDED(oleResult)) ::OleUninitialize();
    if (mutex) {
        ::ReleaseMutex(mutex);
        ::CloseHandle(mutex);
    }
    {
        wchar_t buffer[128] = {};
        ::swprintf(buffer, 128, L"wWinMain exiting code=%d", exitCode);
        tb::debuglog::Line(buffer);
    }
    return exitCode;
}
