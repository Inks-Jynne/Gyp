#include "DebugLog.h"

#include <cstdio>
#include <mutex>
#include <share.h>

namespace tb::debuglog {
namespace {

std::mutex g_mutex;
FILE* g_file = nullptr;
bool g_enabled = false;

const wchar_t* MessageName(UINT message) {
    switch (message) {
    case WM_NCCREATE: return L"WM_NCCREATE";
    case WM_CREATE: return L"WM_CREATE";
    case WM_NCCALCSIZE: return L"WM_NCCALCSIZE";
    case WM_NCACTIVATE: return L"WM_NCACTIVATE";
    case WM_NCHITTEST: return L"WM_NCHITTEST";
    case WM_GETMINMAXINFO: return L"WM_GETMINMAXINFO";
    case WM_WINDOWPOSCHANGING: return L"WM_WINDOWPOSCHANGING";
    case WM_WINDOWPOSCHANGED: return L"WM_WINDOWPOSCHANGED";
    case WM_SIZE: return L"WM_SIZE";
    case WM_MOVE: return L"WM_MOVE";
    case WM_SHOWWINDOW: return L"WM_SHOWWINDOW";
    case WM_SYSCOMMAND: return L"WM_SYSCOMMAND";
    case WM_CLOSE: return L"WM_CLOSE";
    case WM_DESTROY: return L"WM_DESTROY";
    case WM_ACTIVATE: return L"WM_ACTIVATE";
    case WM_ACTIVATEAPP: return L"WM_ACTIVATEAPP";
    case WM_DPICHANGED: return L"WM_DPICHANGED";
    case WM_PAINT: return L"WM_PAINT";
    case WM_ERASEBKGND: return L"WM_ERASEBKGND";
    default: return nullptr;
    }
}

} // namespace

std::wstring Path() {
    wchar_t temp[MAX_PATH] = {};
    ::GetTempPathW(MAX_PATH, temp);
    return std::wstring(temp) + L"Gyp-debug.log";
}

void Init() {
    wchar_t value[8] = {};
    if (::GetEnvironmentVariableW(L"GYP_DEBUG", value, 8) == 0) return;
    const std::wstring path = Path();
    g_file = _wfsopen(path.c_str(), L"w, ccs=UTF-8", _SH_DENYWR);
    g_enabled = g_file != nullptr;
    if (g_enabled) {
        wchar_t head[512] = {};
        ::swprintf(head, 512, L"pid=%lu dpi=%u\n", ::GetCurrentProcessId(), ::GetDpiForSystem());
        Line(head);
    }
}

bool Enabled() { return g_enabled; }

void Line(const std::wstring& text) {
    if (!g_enabled) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_file) return;
    fwprintf(g_file, L"%s\n", text.c_str());
    fflush(g_file);
}

void Message(UINT message, WPARAM wParam, LPARAM lParam) {
    if (!g_enabled) return;
    const wchar_t* name = MessageName(message);
    if (!name) return;
    if (message == WM_NCHITTEST || message == WM_PAINT || message == WM_ERASEBKGND) return;
    wchar_t buffer[512] = {};
    ::swprintf(buffer, 512, L"%-22s wparam=%llu lparam=0x%llX", name,
               static_cast<unsigned long long>(wParam), static_cast<unsigned long long>(lParam));
    Line(buffer);
}

} // namespace tb::debuglog
