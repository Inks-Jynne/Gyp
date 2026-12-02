#include "ContextMenu.h"

#include "ui/TextFormats.h"

#include <d2d1.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

using Microsoft::WRL::ComPtr;

namespace tb::ui {
namespace {

constexpr float kRowHeight = 24.0f;
constexpr float kSeparatorHeight = 7.0f;
constexpr float kPadY = 4.0f;
constexpr float kPadX = 12.0f;
constexpr float kAccelGap = 16.0f;
constexpr float kChildIndent = 12.0f;
constexpr float kCheckGutter = 12.0f;
constexpr float kMinWidth = 64.0f;

struct Row {
    float top = 0.0f;
    float height = 0.0f;
    int entry = -1;   // index into entries
    int child = -1;   // >= 0 for an expanded child
    bool separator = false;
};

struct MenuState {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    const Theme* theme = nullptr;
    float scale = 1.0f;
    IDWriteFactory* dwrite = nullptr;
    std::vector<MenuEntry>* entries = nullptr;
    std::vector<bool> expanded;
    std::vector<Row> rows;
    int hover = -1;
    bool tracking = false;
    UINT_PTR result = 0;
    bool done = false;
    bool activated = false;
    ULONGLONG shownAt = 0;
    float width = 0.0f;
    float height = 0.0f;
    float checkGutter = 0.0f;
    float accelColumn = 0.0f;  // width reserved for accelerators/arrows, 0 when unused
    bool dpiApplied = false;

    ComPtr<ID2D1Factory> d2d;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<IDWriteTextFormat> labelFormat;
    ComPtr<IDWriteTextFormat> accelFormat;
};

MenuState g_menu;
bool g_registered = false;

float TextWidth(IDWriteFactory* dwrite, IDWriteTextFormat* format, const std::wstring& text) {
    if (!dwrite || !format || text.empty()) return 0.0f;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format,
                                        1000.0f, 1000.0f, &layout)) ||
        !layout) {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout->GetMetrics(&metrics))) return 0.0f;
    return metrics.widthIncludingTrailingWhitespace;
}

bool HasChildren(const MenuEntry& entry) { return !entry.children.empty(); }

void RebuildRows(MenuState& state) {
    state.rows.clear();
    float y = kPadY * state.scale;
    for (int i = 0; i < static_cast<int>(state.entries->size()); ++i) {
        const MenuEntry& entry = (*state.entries)[static_cast<size_t>(i)];
        Row row;
        row.entry = i;
        row.separator = entry.separator;
        row.height = (entry.separator ? kSeparatorHeight : kRowHeight) * state.scale;
        row.top = y;
        y += row.height;
        state.rows.push_back(row);

        if (!entry.separator && HasChildren(entry) && state.expanded[static_cast<size_t>(i)]) {
            for (int c = 0; c < static_cast<int>(entry.children.size()); ++c) {
                Row child;
                child.entry = i;
                child.child = c;
                child.height = kRowHeight * state.scale;
                child.top = y;
                y += child.height;
                state.rows.push_back(child);
            }
        }
    }
    state.height = y + kPadY * state.scale;
}

void Measure(MenuState& state) {
    bool anyChecked = false;
    bool anyAccel = false;
    float widestAccel = 0.0f;
    for (const MenuEntry& entry : *state.entries) {
        if (entry.checked) anyChecked = true;
        if (!entry.accel.empty() || HasChildren(entry)) {
            anyAccel = true;
            const std::wstring hint = entry.accel.empty() ? std::wstring(L"\u25b8") : entry.accel;
            widestAccel = std::max(widestAccel,
                                   TextWidth(state.dwrite, state.accelFormat.Get(), hint));
        }
    }
    state.checkGutter = anyChecked ? kCheckGutter * state.scale : 0.0f;
    state.accelColumn = anyAccel ? widestAccel + kAccelGap * state.scale : 0.0f;

    // Width comes from the widest label only: the accelerator column is added once
    // and left at zero when this menu has no hints, check marks or arrows.
    float widestLabel = 0.0f;
    for (const MenuEntry& entry : *state.entries) {
        if (entry.separator) continue;
        widestLabel = std::max(widestLabel, TextWidth(state.dwrite, state.labelFormat.Get(), entry.label));
        // Children only count while their section is expanded: a long category
        // name must not widen the menu before 「移动到」 is opened.
        const size_t index = static_cast<size_t>(&entry - state.entries->data());
        const bool expanded = index < state.expanded.size() && state.expanded[index];
        if (!expanded) continue;
        for (const MenuEntry& child : entry.children) {
            widestLabel = std::max(widestLabel,
                                   TextWidth(state.dwrite, state.labelFormat.Get(), child.label) +
                                       kChildIndent * state.scale);
        }
    }
    const float content = widestLabel + 2.0f * kPadX * state.scale + state.checkGutter +
                          state.accelColumn;
    state.width = std::max(kMinWidth * state.scale, content);
}

int RowAt(MenuState& state, POINT clientPt) {
    const float y = static_cast<float>(clientPt.y);
    for (int i = 0; i < static_cast<int>(state.rows.size()); ++i) {
        const Row& row = state.rows[static_cast<size_t>(i)];
        if (y >= row.top && y < row.top + row.height) return i;
    }
    return -1;
}

bool RowEnabled(const MenuState& state, const Row& row) {
    if (row.separator) return false;
    const MenuEntry& entry = (*state.entries)[static_cast<size_t>(row.entry)];
    if (row.child >= 0) return entry.children[static_cast<size_t>(row.child)].enabled;
    return entry.enabled;
}

void ApplyTheme(MenuState& state) {
    BOOL dark = state.theme->dark ? TRUE : FALSE;
    ::DwmSetWindowAttribute(state.hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    DWORD corner = 2;  // DWMWCP_ROUND
    ::DwmSetWindowAttribute(state.hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));
}

void EnsureTarget(MenuState& state) {
    if (!state.hwnd) return;
    RECT client{};
    ::GetClientRect(state.hwnd, &client);
    const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(std::max<LONG>(1, client.right)),
                                         static_cast<UINT32>(std::max<LONG>(1, client.bottom)));

    if (state.target) {
        // An expanded section grows the window; the target must follow or the
        // extra rows are drawn into a surface that is still the old size.
        const D2D1_SIZE_U current = state.target->GetPixelSize();
        if (current.width != size.width || current.height != size.height) {
            if (FAILED(state.target->Resize(&size))) state.target.Reset();
        }
        if (state.target) return;
    }
    if (!state.d2d) {
        ::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, state.d2d.GetAddressOf());
    }
    if (!state.d2d) return;
    state.d2d->CreateHwndRenderTarget(
        D2D1::RenderTargetProperties(),
        D2D1::HwndRenderTargetProperties(state.hwnd, size), state.target.GetAddressOf());
}

void Paint(MenuState& state) {
    EnsureTarget(state);
    if (!state.target || !state.theme) return;

    ID2D1HwndRenderTarget* target = state.target.Get();
    target->BeginDraw();
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->Clear(state.theme->glass ? state.theme->menuFill : state.theme->menuBackground);

    const float scale = state.scale;
    const float radius = 8.0f * scale;
    const D2D1_RECT_F frame = D2D1::RectF(0.5f, 0.5f, state.width - 0.5f, state.height - 0.5f);

    ComPtr<ID2D1SolidColorBrush> border;
    target->CreateSolidColorBrush(state.theme->menuBorder, border.GetAddressOf());
    if (border) target->DrawRoundedRectangle(D2D1::RoundedRect(frame, radius, radius), border.Get(), 1.0f);

    ComPtr<ID2D1SolidColorBrush> hover;
    target->CreateSolidColorBrush(state.theme->hover, hover.GetAddressOf());
    ComPtr<ID2D1SolidColorBrush> separatorBrush;
    target->CreateSolidColorBrush(state.theme->menuBorder, separatorBrush.GetAddressOf());
    ComPtr<ID2D1SolidColorBrush> textBrush;
    target->CreateSolidColorBrush(state.theme->text, textBrush.GetAddressOf());
    ComPtr<ID2D1SolidColorBrush> secondaryBrush;
    target->CreateSolidColorBrush(state.theme->textSecondary, secondaryBrush.GetAddressOf());
    ComPtr<ID2D1SolidColorBrush> dangerBrush;
    target->CreateSolidColorBrush(state.theme->danger, dangerBrush.GetAddressOf());
    ComPtr<ID2D1SolidColorBrush> accentBrush;
    target->CreateSolidColorBrush(state.theme->accent, accentBrush.GetAddressOf());

    for (int i = 0; i < static_cast<int>(state.rows.size()); ++i) {
        const Row& row = state.rows[static_cast<size_t>(i)];
        const float top = row.top;
        if (row.separator) {
            const float y = top + row.height * 0.5f;
            const D2D1_RECT_F line = D2D1::RectF(kPadX * scale * 0.75f, y, state.width - kPadX * scale * 0.75f, y + 1.0f);
            if (separatorBrush) target->FillRectangle(line, separatorBrush.Get());
            continue;
        }

        const MenuEntry& entry = (*state.entries)[static_cast<size_t>(row.entry)];
        const bool Expandable = HasChildren(entry) && row.child < 0;
        const bool enabled = RowEnabled(state, row);
        const bool hovered = (i == state.hover);

        if (hovered) {
            const D2D1_RECT_F fill = D2D1::RectF(4.0f * scale, top + 1.0f * scale,
                                                 state.width - 4.0f * scale, top + row.height - 1.0f * scale);
            (void)0;
            if (hover) target->FillRoundedRectangle(D2D1::RoundedRect(fill, 6.0f * scale, 6.0f * scale),
                                                    hover.Get());
        }

        const MenuEntry* text = &entry;
        if (row.child >= 0) text = &entry.children[static_cast<size_t>(row.child)];

        D2D1_COLOR_F color = state.theme->text;
        if (!enabled) color = ColorWithAlpha(state.theme->textSecondary, 0.55f);
        else if (text->danger) color = state.theme->danger;
        ID2D1SolidColorBrush* brush = textBrush.Get();
        if (!enabled) {
            if (secondaryBrush) {
                secondaryBrush->SetColor(color);
                brush = secondaryBrush.Get();
            }
        } else if (text->danger && dangerBrush) {
            brush = dangerBrush.Get();
        }

        const float indent = (row.child >= 0 ? kChildIndent : 0.0f) * scale;
        const float textLeft = kPadX * scale + state.checkGutter + indent;

        if (text->checked && accentBrush) {
            // Drawn, not typeset: the product font has no U+2713 glyph.
            const float cx = kPadX * scale + 3.0f * scale;
            const float cy = top + row.height * 0.5f;
            const float s = scale;
            target->DrawLine(D2D1::Point2F(cx - 3.0f * s, cy), D2D1::Point2F(cx - 0.8f * s, cy + 2.6f * s),
                             accentBrush.Get(), 1.6f * s);
            target->DrawLine(D2D1::Point2F(cx - 0.8f * s, cy + 2.6f * s), D2D1::Point2F(cx + 3.4f * s, cy - 2.6f * s),
                             accentBrush.Get(), 1.6f * s);
        }
        if (state.labelFormat) {
            ComPtr<IDWriteTextLayout> layout;
            if (SUCCEEDED(state.dwrite->CreateTextLayout(text->label.c_str(),
                                                         static_cast<UINT32>(text->label.size()),
                                                         state.labelFormat.Get(),
                                                         state.width, row.height, &layout)) &&
                layout) {
                layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                target->DrawTextLayout(D2D1::Point2F(textLeft, top), layout.Get(), brush,
                                       D2D1_DRAW_TEXT_OPTIONS_NONE);
            }
        }

        // Right side: accelerator or the expand chevron.
        std::wstring right;
        if (Expandable) {
            right = state.expanded[static_cast<size_t>(row.entry)] ? L"\u25be" : L"\u25b8";
        } else if (!text->accel.empty()) {
            right = text->accel;
        }
        if (!right.empty() && state.accelFormat) {
            const float rightWidth = TextWidth(state.dwrite, state.accelFormat.Get(), right);
            ComPtr<IDWriteTextLayout> layout;
            if (SUCCEEDED(state.dwrite->CreateTextLayout(right.c_str(),
                                                         static_cast<UINT32>(right.size()),
                                                         state.accelFormat.Get(), rightWidth + 4.0f,
                                                         row.height, &layout)) &&
                layout) {
                layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                ID2D1SolidColorBrush* rightBrush =
                    (Expandable && accentBrush) ? accentBrush.Get() : secondaryBrush.Get();
                target->DrawTextLayout(
                    D2D1::Point2F(state.width - kPadX * scale - rightWidth, top), layout.Get(),
                    rightBrush ? rightBrush : brush, D2D1_DRAW_TEXT_OPTIONS_NONE);
            }
        }
    }

    const HRESULT hr = target->EndDraw();
    if (hr == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) state.target.Reset();
}

void Dismiss(MenuState& state, UINT_PTR result) {
    // Whatever closed the menu first wins: a deactivation that arrives while the
    // window is being torn down must not wipe the id the user just picked.
    if (state.done) return;
    state.result = result;
    state.done = true;
}

// Shared by mouse-down and keyboard activation.
void ActivateRow(MenuState& state, int index) {
    if (index < 0 || index >= static_cast<int>(state.rows.size())) return;
    const Row& row = state.rows[static_cast<size_t>(index)];
    if (row.separator || !RowEnabled(state, row)) return;

    const MenuEntry& entry = (*state.entries)[static_cast<size_t>(row.entry)];
    if (row.child >= 0) {
        Dismiss(state, entry.children[static_cast<size_t>(row.child)].id);
        return;
    }
    if (HasChildren(entry)) {
        state.expanded[static_cast<size_t>(row.entry)] = !state.expanded[static_cast<size_t>(row.entry)];
        RebuildRows(state);

        RECT frame{};
        ::GetWindowRect(state.hwnd, &frame);
        int left = frame.left;
        int top = frame.top;
        const int width = static_cast<int>(std::lround(state.width));
        const int height = static_cast<int>(std::lround(state.height));

        // Growing downward must not push the menu off the screen.
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        const HMONITOR monitor = ::MonitorFromRect(&frame, MONITOR_DEFAULTTONEAREST);
        if (monitor && ::GetMonitorInfoW(monitor, &info)) {
            if (top + height > info.rcWork.bottom) top = info.rcWork.bottom - height;
            if (top < info.rcWork.top) top = info.rcWork.top;
            if (left + width > info.rcWork.right) left = info.rcWork.right - width;
            if (left < info.rcWork.left) left = info.rcWork.left;
        }

        ::SetWindowPos(state.hwnd, HWND_TOPMOST, left, top, width, height, SWP_NOACTIVATE);
        ::InvalidateRect(state.hwnd, nullptr, TRUE);
        return;
    }
    Dismiss(state, entry.id);
}

LRESULT CALLBACK MenuProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    MenuState& state = g_menu;

    switch (message) {
    case WM_CREATE:
        state.hwnd = hwnd;
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_ACTIVATE;
    case WM_ACTIVATE:
        // Only close on a real deactivation: a popup that never got activated
        // (the app may be denied the foreground) must not dismiss itself at once.
        if (LOWORD(wParam) == WA_INACTIVE) {
            // A popup opened from the tray can be deactivated by the shell the moment
            // it appears; only a later deactivation means "the user clicked away".
            const bool settled = state.shownAt != 0 &&
                                 ::GetTickCount64() - state.shownAt > 250;
            if (state.activated && settled && !state.done) Dismiss(state, 0);
        } else {
            state.activated = true;
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        ::BeginPaint(hwnd, &ps);
        Paint(state);
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE: {
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        const int index = RowAt(state, pt);
        if (index != state.hover) {
            state.hover = index;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (!state.tracking) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            ::TrackMouseEvent(&track);
            state.tracking = true;
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        state.tracking = false;
        state.hover = -1;
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        RECT client{};
        ::GetClientRect(hwnd, &client);
        if (!::PtInRect(&client, pt)) {
            Dismiss(state, 0);
            return 0;
        }
        ActivateRow(state, RowAt(state, pt));
        return 0;
    }
    case WM_LBUTTONUP:
        return 0;
    case WM_KEYDOWN: {
        const int count = static_cast<int>(state.rows.size());
        if (wParam == VK_ESCAPE) {
            Dismiss(state, 0);
            return 0;
        }
        if (wParam == VK_RETURN) {
            if (state.hover >= 0 && state.hover < count) {
                const Row& row = state.rows[static_cast<size_t>(state.hover)];
                if (!row.separator && RowEnabled(state, row)) {
                    const MenuEntry& entry = (*state.entries)[static_cast<size_t>(row.entry)];
                    if (row.child >= 0) {
                        Dismiss(state, entry.children[static_cast<size_t>(row.child)].id);
                    } else if (HasChildren(entry)) {
                        state.expanded[static_cast<size_t>(row.entry)] =
                            !state.expanded[static_cast<size_t>(row.entry)];
                        RebuildRows(state);
                    } else {
                        Dismiss(state, entry.id);
                    }
                }
            }
            return 0;
        }
        if (wParam == VK_DOWN || wParam == VK_UP) {
            const int step = (wParam == VK_DOWN) ? 1 : -1;
            int index = state.hover;
            for (int guard = 0; guard < count; ++guard) {
                index += step;
                if (index < 0) index = count - 1;
                if (index >= count) index = 0;
                const Row& row = state.rows[static_cast<size_t>(index)];
                if (!row.separator && RowEnabled(state, row)) break;
            }
            state.hover = index;
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == VK_RIGHT) {
            if (state.hover >= 0 && state.hover < count) {
                const Row& row = state.rows[static_cast<size_t>(state.hover)];
                const MenuEntry& entry = (*state.entries)[static_cast<size_t>(row.entry)];
                if (!row.separator && HasChildren(entry) &&
                    !state.expanded[static_cast<size_t>(row.entry)]) {
                    state.expanded[static_cast<size_t>(row.entry)] = true;
                    RebuildRows(state);
                    ::InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }
        if (wParam == VK_LEFT) {
            if (state.hover >= 0 && state.hover < count) {
                const Row& row = state.rows[static_cast<size_t>(state.hover)];
                if (row.child >= 0) {
                    state.expanded[static_cast<size_t>(row.entry)] = false;
                    RebuildRows(state);
                    ::InvalidateRect(hwnd, nullptr, FALSE);
                } else if (!row.separator) {
                    const MenuEntry& entry = (*state.entries)[static_cast<size_t>(row.entry)];
                    if (HasChildren(entry) && state.expanded[static_cast<size_t>(row.entry)]) {
                        state.expanded[static_cast<size_t>(row.entry)] = false;
                        RebuildRows(state);
                        ::InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
            }
            return 0;
        }
        return 0;
    }
    case WM_RBUTTONDOWN: {
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        RECT client{};
        ::GetClientRect(hwnd, &client);
        if (!::PtInRect(&client, pt)) Dismiss(state, 0);
        return 0;
    }
    case WM_CLOSE:
        Dismiss(state, 0);
        return 0;
    case WM_DPICHANGED: {
        const float dpi = static_cast<float>(HIWORD(wParam));
        state.scale = dpi / 96.0f;
        return 0;
    }
    case WM_DESTROY:
        state.hwnd = nullptr;
        return 0;
    default:
        break;
    }
    return ::DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace

bool PopupMenuOpen() {
    return g_menu.hwnd != nullptr && ::IsWindow(g_menu.hwnd) != 0;
}

void ClosePopupMenu() {
    if (PopupMenuOpen()) ::PostMessageW(g_menu.hwnd, WM_CLOSE, 0, 0);
}

UINT_PTR ShowPopupMenu(HWND owner, POINT screenPt, const Theme& theme, float scale,
                       IDWriteFactory* dwrite, std::vector<MenuEntry> entries) {
    if (entries.empty() || !dwrite) return 0;

    if (!g_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &MenuProc;
        wc.hInstance = ::GetModuleHandleW(nullptr);
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"Gyp.PopupMenu";
        ::RegisterClassExW(&wc);
        g_registered = true;
    }

    MenuState& state = g_menu;
    state = MenuState();
    state.owner = owner;
    state.theme = &theme;
    state.scale = scale > 0.0f ? scale : 1.0f;
    state.dwrite = dwrite;
    state.entries = &entries;
    state.expanded.assign(entries.size(), false);

    // The menu must use the same face as the rest of the app.
    const std::wstring resolved = CurrentUiFamily();
    const wchar_t* family = resolved.empty() ? kUiFontFamily : resolved.c_str();

    if (FAILED(dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                        13.0f * state.scale, L"zh-cn",
                                        state.labelFormat.GetAddressOf()))) {
        return 0;
    }
    state.labelFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    state.labelFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    if (SUCCEEDED(dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                           DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                           11.5f * state.scale, L"zh-cn",
                                           state.accelFormat.GetAddressOf()))) {
        state.accelFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        state.accelFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    Measure(state);
    RebuildRows(state);

    int width = static_cast<int>(std::lround(state.width));
    int height = static_cast<int>(std::lround(state.height));

    // Keep the popup inside the work area of the monitor under the cursor.
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    const HMONITOR monitor =
        ::MonitorFromPoint(screenPt, MONITOR_DEFAULTTONEAREST);
    if (monitor && ::GetMonitorInfoW(monitor, &info)) {
        if (screenPt.x + width > info.rcWork.right) screenPt.x = info.rcWork.right - width;
        if (screenPt.y + height > info.rcWork.bottom) screenPt.y = info.rcWork.bottom - height;
        screenPt.x = std::max<LONG>(info.rcWork.left, screenPt.x);
        screenPt.y = std::max<LONG>(info.rcWork.top, screenPt.y);
    }

    HWND hwnd = ::CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"Gyp.PopupMenu", L"",
                                  WS_POPUP, screenPt.x, screenPt.y, width, height, owner, nullptr,
                                  ::GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return 0;

    state.width = static_cast<float>(width);
    state.height = static_cast<float>(height);
    state.hwnd = hwnd;
    ApplyTheme(state);

    state.shownAt = ::GetTickCount64();
    ::ShowWindow(hwnd, SW_SHOWNA);
    ::SetForegroundWindow(hwnd);
    ::SetFocus(hwnd);
    ::SetCapture(hwnd);

    MSG msg{};
    while (!state.done && ::GetMessageW(&msg, nullptr, 0, 0)) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    if (::GetCapture() == hwnd) ::ReleaseCapture();
    ::DestroyWindow(hwnd);
    if (state.target) state.target.Reset();
    return state.result;
}

} // namespace tb::ui