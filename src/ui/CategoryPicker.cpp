#include "CategoryPicker.h"

#include "Theme.h"
#include "ui/TextFormats.h"

#include <algorithm>
#include <cmath>
#include <dwrite.h>
#include <windowsx.h>

#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER (WM_USER + 1)
#endif
#include <wrl/client.h>

namespace tb {
namespace ui {
namespace {

using Microsoft::WRL::ComPtr;

constexpr float kRowHeight = 26.0f;
constexpr float kPadX = 10.0f;
constexpr float kFilterHeight = 34.0f;
constexpr float kPanelPad = 6.0f;
constexpr int kEditId = 4200;

struct Picker {
    HWND hwnd = nullptr;
    HWND edit = nullptr;
    IDWriteFactory* dwrite = nullptr;
    const Theme* theme = nullptr;
    float scale = 1.0f;
    std::vector<std::wstring> names;
    std::vector<int> filtered;   // indices into names, already filtered
    int current = -1;            // selection inside filtered
    int hover = -1;
    float scroll = 0.0f;         // pixels
    bool done = false;
    bool accepted = false;
    int result = -1;
    float width = 300.0f;
    float listTop = 0.0f;
    float listHeight = 0.0f;
    std::wstring filter;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<IDWriteTextFormat> rowFormat;
    ComPtr<IDWriteTextFormat> smallFormat;
};

Picker g_picker;

float RowHeightOf(const Picker& p) { return kRowHeight * p.scale; }
float ListTopOf(const Picker& p) { return (kPanelPad + kFilterHeight + 4.0f) * p.scale; }
float MaxListHeight(const Picker& p) { return 300.0f * p.scale; }

void ApplyFilter(Picker& p) {
    p.filtered.clear();
    if (p.filter.empty()) {
        for (int i = 0; i < static_cast<int>(p.names.size()); ++i) p.filtered.push_back(i);
    } else {
        // Case-insensitive substring match on the name.
        std::wstring needle = p.filter;
        std::transform(needle.begin(), needle.end(), needle.begin(), towlower);
        for (int i = 0; i < static_cast<int>(p.names.size()); ++i) {
            std::wstring name = p.names[static_cast<size_t>(i)];
            std::transform(name.begin(), name.end(), name.begin(), towlower);
            if (name.find(needle) != std::wstring::npos) p.filtered.push_back(i);
        }
    }
    p.current = p.filtered.empty() ? -1 : 0;
    p.hover = -1;
    p.scroll = 0.0f;
}

void EnsureVisible(Picker& p) {
    if (p.current < 0) return;
    const float rowH = RowHeightOf(p);
    const float top = static_cast<float>(p.current) * rowH;
    const float bottom = top + rowH;
    if (top < p.scroll) p.scroll = top;
    if (bottom > p.scroll + p.listHeight) p.scroll = bottom - p.listHeight;
    p.scroll = std::clamp(p.scroll, 0.0f,
                          std::max(0.0f, static_cast<float>(p.filtered.size()) * rowH - p.listHeight));
}

void Layout(Picker& p) {
    const float rowH = RowHeightOf(p);
    const float contentH = static_cast<float>(p.filtered.size()) * rowH;
    p.listTop = ListTopOf(p);
    p.listHeight = std::min(contentH, MaxListHeight(p));
    const float height = p.listTop + p.listHeight + kPanelPad * p.scale;
    if (p.hwnd) {
        const int w = static_cast<int>(std::lround(p.width * p.scale));
        const int h = static_cast<int>(std::lround(height));
        ::SetWindowPos(p.hwnd, HWND_TOP, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (p.edit) {
        const int x = static_cast<int>(std::lround(kPanelPad * p.scale));
        const int y = static_cast<int>(std::lround(kPanelPad * p.scale));
        const int w = static_cast<int>(std::lround((p.width - 2.0f * kPanelPad) * p.scale));
        const int h = static_cast<int>(std::lround(kFilterHeight * p.scale - 10.0f));
        ::SetWindowPos(p.edit, HWND_TOP, x, y + 5, w, h, SWP_NOZORDER);
    }
}

int RowAt(const Picker& p, POINT pt) {
    const float y = static_cast<float>(pt.y) - p.listTop + p.scroll;
    if (pt.y < p.listTop || pt.y > p.listTop + p.listHeight) return -1;
    const int index = static_cast<int>(y / RowHeightOf(p));
    if (index < 0 || index >= static_cast<int>(p.filtered.size())) return -1;
    return index;
}
void PaintPicker(Picker& p) {
    if (!p.target || !p.theme) return;
    ID2D1RenderTarget* t = p.target.Get();
    t->BeginDraw();
    t->SetTransform(D2D1::Matrix3x2F::Identity());
    // The window is not layered, so the base has to be opaque; the card is drawn
    // on top of it corner to corner.
    t->Clear(p.theme->dark ? D2D1::ColorF(0.08f, 0.07f, 0.12f) : D2D1::ColorF(0.97f, 0.96f, 0.99f));

    const Theme& th = *p.theme;
    const float s = p.scale;
    const float width = p.width * s;

    ComPtr<ID2D1SolidColorBrush> panel;
    ComPtr<ID2D1SolidColorBrush> border;
    ComPtr<ID2D1SolidColorBrush> text;
    ComPtr<ID2D1SolidColorBrush> sub;
    ComPtr<ID2D1SolidColorBrush> accent;
    ComPtr<ID2D1SolidColorBrush> hover;
    t->CreateSolidColorBrush(th.menuFill, panel.GetAddressOf());
    t->CreateSolidColorBrush(th.menuBorder, border.GetAddressOf());
    t->CreateSolidColorBrush(th.text, text.GetAddressOf());
    t->CreateSolidColorBrush(th.textSecondary, sub.GetAddressOf());
    t->CreateSolidColorBrush(th.accent, accent.GetAddressOf());
    t->CreateSolidColorBrush(th.hover, hover.GetAddressOf());

    // Panel: a soft floating card over an even softer shadow.
    const D2D1_RECT_F self = D2D1::RectF(0.0f, 0.0f, width, p.listTop + p.listHeight + kPanelPad * s);
    if (panel) t->FillRoundedRectangle(D2D1::RoundedRect(self, 10.0f * s, 10.0f * s), panel.Get());
    if (border) t->DrawRoundedRectangle(D2D1::RoundedRect(self, 10.0f * s, 10.0f * s), border.Get(), 1.0f);

    // The filter box frame sits behind the native EDIT.
    const D2D1_RECT_F filterBox =
        D2D1::RectF(kPanelPad * s, kPanelPad * s, width - kPanelPad * s,
                    (kPanelPad + kFilterHeight) * s);
    if (auto field = [&] {
            ComPtr<ID2D1SolidColorBrush> brush;
            t->CreateSolidColorBrush(th.inputBackground, brush.GetAddressOf());
            return brush;
        }()) {
        t->FillRoundedRectangle(D2D1::RoundedRect(filterBox, 7.0f * s, 7.0f * s), field.Get());
    }

    // Rows.
    t->PushAxisAlignedClip(D2D1::RectF(0.0f, p.listTop, width, p.listTop + p.listHeight),
                           D2D1_ANTIALIAS_MODE_ALIASED);
    const float rowH = RowHeightOf(p);
    const int first = static_cast<int>(p.scroll / rowH);
    const int visible = static_cast<int>(p.listHeight / rowH) + 2;
    for (int i = first; i < std::min<int>(first + visible, static_cast<int>(p.filtered.size())); ++i) {
        const float y = p.listTop + static_cast<float>(i) * rowH - p.scroll;
        const D2D1_RECT_F row =
            D2D1::RectF(kPanelPad * s, y, width - kPanelPad * s, y + rowH);
        if (i == p.current || i == p.hover) {
            if (hover) {
                t->FillRoundedRectangle(D2D1::RoundedRect(row, 6.0f * s, 6.0f * s), hover.Get());
            }
        }
        if (p.rowFormat && text) {
            const std::wstring& name = p.names[static_cast<size_t>(p.filtered[static_cast<size_t>(i)])];
            t->DrawTextW(name.c_str(), static_cast<UINT32>(name.size()), p.rowFormat.Get(),
                         D2D1::RectF(row.left + 10.0f * s, row.top, row.right - 8.0f * s, row.bottom),
                         text.Get());
        }
    }
    t->PopAxisAlignedClip();

    if (p.filtered.empty() && p.smallFormat && sub) {
        const wchar_t* empty = L"\u6ca1\u6709\u5339\u914d\u7684\u5206\u7c7b";
        t->DrawTextW(empty, static_cast<UINT32>(wcslen(empty)), p.smallFormat.Get(),
                     D2D1::RectF(kPanelPad * s, p.listTop, width, p.listTop + 40.0f * s), sub.Get());
    }

    // Scroll indicator when the list is longer than the window.
    if (p.filtered.size() * rowH > p.listHeight + 0.5f) {
        const float trackTop = p.listTop;
        const float trackH = p.listHeight;
        const float ratio = p.listHeight / (static_cast<float>(p.filtered.size()) * rowH);
        const float thumbH = std::max(24.0f * s, trackH * ratio);
        const float maxScroll = static_cast<float>(p.filtered.size()) * rowH - p.listHeight;
        const float thumbTop = trackTop + (trackH - thumbH) * (p.scroll / std::max(1.0f, maxScroll));
        if (sub) {
            const D2D1_RECT_F thumb =
                D2D1::RectF(width - 5.0f * s, thumbTop, width - 2.0f * s, thumbTop + thumbH);
            t->FillRoundedRectangle(D2D1::RoundedRect(thumb, 1.5f * s, 1.5f * s), sub.Get());
        }
    }

    const HRESULT hr = t->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) p.target.Reset();
}

void EnsureTarget(Picker& p) {
    if (p.target) return;
    RECT client{};
    if (!p.hwnd || !::GetClientRect(p.hwnd, &client)) return;
    if (!p.d2d) {
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, p.d2d.GetAddressOf());
    }
    if (!p.d2d) return;
    p.d2d->CreateHwndRenderTarget(
        D2D1::RenderTargetProperties(),
        D2D1::HwndRenderTargetProperties(p.hwnd,
                                         D2D1::SizeU(std::max<LONG>(1, client.right),
                                                     std::max<LONG>(1, client.bottom))),
        p.target.GetAddressOf());
}
void Accept(Picker& p) {
    if (p.current >= 0 && p.current < static_cast<int>(p.filtered.size())) {
        p.result = p.filtered[static_cast<size_t>(p.current)];
        p.accepted = true;
    }
    p.done = true;
}

LRESULT CALLBACK EditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    Picker& p = g_picker;
    switch (msg) {
    case WM_KEYDOWN:
        if (wParam == VK_DOWN || wParam == VK_UP) {
            const int step = (wParam == VK_DOWN) ? 1 : -1;
            if (!p.filtered.empty()) {
                p.current = std::clamp(p.current + step, 0, static_cast<int>(p.filtered.size()) - 1);
                EnsureVisible(p);
                if (p.hwnd) ::InvalidateRect(p.hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == VK_HOME || wParam == VK_END || wParam == VK_PRIOR || wParam == VK_NEXT) {
            if (p.hwnd) ::PostMessageW(p.hwnd, WM_KEYDOWN, wParam, 0);
            return 0;
        }
        if (wParam == VK_RETURN) {
            Accept(p);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            p.done = true;
            return 0;
        }
        break;
    case WM_CHAR:
        if (wParam == VK_RETURN || wParam == VK_ESCAPE || wParam == VK_UP || wParam == VK_DOWN) {
            return 0;
        }
        break;
    default:
        break;
    }
    return ::CallWindowProcW(reinterpret_cast<WNDPROC>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA)),
                             hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK PickerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    Picker& p = g_picker;
    switch (msg) {
    case WM_PAINT: {
        EnsureTarget(p);
        PaintPicker(p);
        ::ValidateRect(hwnd, nullptr);
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        // Keep the filter field the same tint as the card.
        HDC dc = reinterpret_cast<HDC>(wParam);
        static HBRUSH brush = nullptr;
        if (brush) ::DeleteObject(brush);
        const D2D1_COLOR_F& c = p.theme->inputBackground;
        brush = ::CreateSolidBrush(RGB(static_cast<BYTE>(c.r * 255), static_cast<BYTE>(c.g * 255),
                                       static_cast<BYTE>(c.b * 255)));
        ::SetBkColor(dc, RGB(static_cast<BYTE>(c.r * 255), static_cast<BYTE>(c.g * 255),
                             static_cast<BYTE>(c.b * 255)));
        const D2D1_COLOR_F& t = p.theme->text;
        ::SetTextColor(dc, RGB(static_cast<BYTE>(t.r * 255), static_cast<BYTE>(t.g * 255),
                               static_cast<BYTE>(t.b * 255)));
        return reinterpret_cast<LRESULT>(brush);
    }
    case WM_COMMAND:
        if (HIWORD(wParam) == EN_CHANGE && p.edit) {
            wchar_t buffer[128] = {};
            ::GetWindowTextW(p.edit, buffer, 128);
            p.filter = buffer;
            ApplyFilter(p);
            Layout(p);
            ::InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        return 0;
    case WM_MOUSEMOVE: {
        const int row = RowAt(p, POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
        if (row != p.hover) {
            p.hover = row;
            if (row >= 0) p.current = row;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        const int row = RowAt(p, POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
        if (row >= 0) {
            p.current = row;
            Accept(p);
        } else {
            p.done = true;
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        const float rowH = RowHeightOf(p);
        p.scroll -= static_cast<float>(delta) / WHEEL_DELTA * rowH * 3.0f;
        p.scroll = std::clamp(p.scroll, 0.0f,
                              std::max(0.0f, static_cast<float>(p.filtered.size()) * rowH - p.listHeight));
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_KEYDOWN: {
        if (wParam == VK_DOWN || wParam == VK_UP) {
            const int step = (wParam == VK_DOWN) ? 1 : -1;
            if (!p.filtered.empty()) {
                p.current = std::clamp(p.current + step, 0, static_cast<int>(p.filtered.size()) - 1);
                EnsureVisible(p);
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == VK_HOME || wParam == VK_END) {
            if (!p.filtered.empty()) {
                p.current = (wParam == VK_HOME) ? 0 : static_cast<int>(p.filtered.size()) - 1;
                EnsureVisible(p);
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == VK_PRIOR || wParam == VK_NEXT) {
            const int page = static_cast<int>(p.listHeight / RowHeightOf(p));
            const int step = (wParam == VK_NEXT) ? page : -page;
            if (!p.filtered.empty()) {
                p.current = std::clamp(p.current + step, 0, static_cast<int>(p.filtered.size()) - 1);
                EnsureVisible(p);
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == VK_RETURN) {
            Accept(p);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            p.done = true;
            return 0;
        }
        break;
    }
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) {
            p.done = true;
        }
        return 0;
    default:
        break;
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int ShowCategoryPicker(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                       const std::vector<std::wstring>& names, int currentIndex, POINT screenPt) {
    if (names.empty()) return -1;

    Picker& p = g_picker;
    p = Picker{};
    p.dwrite = dwrite;
    p.theme = &theme;
    p.scale = scale > 0.0f ? scale : 1.0f;
    p.names = names;
    p.width = 300.0f;
    p.current = 0;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = PickerProc;
        wc.hInstance = ::GetModuleHandleW(nullptr);
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"Gyp.CategoryPicker";
        ::RegisterClassExW(&wc);
        registered = true;
    }

    ApplyFilter(p);
    if (currentIndex >= 0) {
        for (int i = 0; i < static_cast<int>(p.filtered.size()); ++i) {
            if (p.filtered[static_cast<size_t>(i)] == currentIndex) {
                p.current = i;
                break;
            }
        }
    }
    p.hover = -1;

    // Fit inside the work area of the monitor the menu came from.
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    const HMONITOR monitor = ::MonitorFromPoint(screenPt, MONITOR_DEFAULTTONEAREST);
    ::GetMonitorInfoW(monitor, &info);
    const int maxH = static_cast<int>((info.rcWork.bottom - info.rcWork.top) * 0.7);
    const float rowH = RowHeightOf(p);
    const float wanted = ListTopOf(p) + std::min(static_cast<float>(p.filtered.size()) * rowH,
                                                 MaxListHeight(p)) +
                         kPanelPad * p.scale;
    int height = static_cast<int>(std::lround(std::min(wanted, static_cast<float>(maxH))));

    const int w = static_cast<int>(std::lround(p.width * p.scale));
    int x = screenPt.x;
    int y = screenPt.y;
    if (x + w > info.rcWork.right) x = info.rcWork.right - w;
    if (y + height > info.rcWork.bottom) y = info.rcWork.bottom - height;
    if (x < info.rcWork.left) x = info.rcWork.left;
    if (y < info.rcWork.top) y = info.rcWork.top;

    p.hwnd = ::CreateWindowExW(WS_EX_TOOLWINDOW, L"Gyp.CategoryPicker", L"",
                               WS_POPUP | WS_CLIPCHILDREN, x, y, w, height, owner, nullptr,
                               ::GetModuleHandleW(nullptr), nullptr);
    if (!p.hwnd) return -1;

    const int editX = static_cast<int>(std::lround(kPanelPad * p.scale));
    const int editY = static_cast<int>(std::lround((kPanelPad + 5.0f) * p.scale));
    const int editW = w - 2 * editX;
    const int editH = static_cast<int>(std::lround(kFilterHeight * p.scale - 10.0f));
    p.edit = ::CreateWindowExW(0, L"EDIT", L"",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, editX, editY,
                               editW, editH, p.hwnd,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditId)),
                               ::GetModuleHandleW(nullptr), nullptr);
    if (p.edit) {
        // Quiet field: same background as the card so no white square shows.
        ::SendMessageW(p.edit, EM_SETCUEBANNER, TRUE,
                       reinterpret_cast<LPARAM>(L"\u8f93\u5165\u540d\u79f0\u7b5b\u9009"));
        const LRESULT oldProc = ::SetWindowLongPtrW(
            p.edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditProc));
        ::SetWindowLongPtrW(p.edit, GWLP_USERDATA, oldProc);
    }

    if (p.dwrite) {
        if (SUCCEEDED(p.dwrite->CreateTextFormat(
                kUiFontFamily, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, 13.0f * p.scale, L"zh-cn",
                p.rowFormat.GetAddressOf())) &&
            p.rowFormat) {
            p.rowFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            p.rowFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
        if (SUCCEEDED(p.dwrite->CreateTextFormat(
                kUiFontFamily, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, 12.0f * p.scale, L"zh-cn",
                p.smallFormat.GetAddressOf())) &&
            p.smallFormat) {
            p.smallFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }

    Layout(p);
    ::ShowWindow(p.hwnd, SW_SHOW);
    ::SetForegroundWindow(p.hwnd);
    if (p.edit) ::SetFocus(p.edit);

    MSG msg{};
    while (!p.done && ::GetMessageW(&msg, nullptr, 0, 0)) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    const int result = p.accepted ? p.result : -1;
    if (p.hwnd && ::IsWindow(p.hwnd)) ::DestroyWindow(p.hwnd);
    p.hwnd = nullptr;
    p.edit = nullptr;
    p.target.Reset();
    return result;
}

} // namespace ui
} // namespace tb
