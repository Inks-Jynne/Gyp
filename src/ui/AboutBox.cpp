#include "AboutBox.h"

#include <d2d1.h>
#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <wrl/client.h>

#include <windowsx.h>

#include "ui/TextFormats.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwmapi.lib")

namespace tb::ui {
namespace {

using Microsoft::WRL::ComPtr;

constexpr float kWidth = 400.0f;
constexpr float kPadding = 22.0f;
constexpr float kMarkSize = 34.0f;
constexpr float kButtonWidth = 78.0f;
constexpr float kButtonHeight = 30.0f;

struct AboutState {
    HWND hwnd = nullptr;
    const Theme* theme = nullptr;
    float scale = 1.0f;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<IDWriteTextFormat> titleFormat;
    ComPtr<IDWriteTextFormat> versionFormat;
    ComPtr<IDWriteTextFormat> bodyFormat;
    ComPtr<IDWriteTextFormat> buttonFormat;
    ComPtr<IDWriteTextLayout> bodyLayout;
    bool buttonHover = false;
    bool done = false;
};

AboutState g_about;
bool g_registered = false;

D2D1_COLOR_F WithAlpha(const D2D1_COLOR_F& colour, float alpha) {
    return D2D1::ColorF(colour.r, colour.g, colour.b, alpha);
}

void EnsureTarget(AboutState& state) {
    if (!state.hwnd) return;
    RECT client{};
    ::GetClientRect(state.hwnd, &client);
    const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(std::max<LONG>(1, client.right)),
                                         static_cast<UINT32>(std::max<LONG>(1, client.bottom)));
    if (!state.d2d) {
        ::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, state.d2d.GetAddressOf());
    }
    if (state.target) {
        const D2D1_SIZE_U current = state.target->GetPixelSize();
        if (current.width != size.width || current.height != size.height) {
            if (FAILED(state.target->Resize(&size))) state.target.Reset();
        }
        if (state.target) return;
    }
    if (!state.d2d) return;
    RECT window{};
    ::GetWindowRect(state.hwnd, &window);
    const D2D1_SIZE_F pixels = D2D1::SizeF(static_cast<float>(size.width), static_cast<float>(size.height));
    state.d2d->CreateHwndRenderTarget(
        D2D1::RenderTargetProperties(),
        D2D1::HwndRenderTargetProperties(state.hwnd, size),
        state.target.GetAddressOf());
    (void)pixels;
    (void)window;
}

D2D1_RECT_F ButtonRect(const AboutState& state) {
    RECT client{};
    ::GetClientRect(state.hwnd, &client);
    const float right = static_cast<float>(client.right) - kPadding * state.scale;
    const float bottom = static_cast<float>(client.bottom) - kPadding * state.scale;
    return D2D1::RectF(right - kButtonWidth * state.scale,
                       bottom - kButtonHeight * state.scale, right, bottom);
}

void Paint(AboutState& state) {
    EnsureTarget(state);
    if (!state.target || !state.theme) return;

    ID2D1HwndRenderTarget* target = state.target.Get();
    target->BeginDraw();
    RECT client{};
    ::GetClientRect(state.hwnd, &client);
    const float width = static_cast<float>(client.right);
    const float height = static_cast<float>(client.bottom);
    const float scale = state.scale;
    const Theme& theme = *state.theme;

    // Panel + hairline border, same material as the menus.
    const D2D1_COLOR_F panel = theme.glass ? theme.menuFill : theme.menuBackground;
    ComPtr<ID2D1SolidColorBrush> panelBrush, borderBrush, textBrush, secondaryBrush, accentBrush;
    target->CreateSolidColorBrush(panel, panelBrush.GetAddressOf());
    target->CreateSolidColorBrush(theme.menuBorder, borderBrush.GetAddressOf());
    target->CreateSolidColorBrush(theme.text, textBrush.GetAddressOf());
    target->CreateSolidColorBrush(theme.textSecondary, secondaryBrush.GetAddressOf());
    target->CreateSolidColorBrush(theme.accent, accentBrush.GetAddressOf());
    if (!panelBrush || !borderBrush || !textBrush || !secondaryBrush || !accentBrush) {
        target->EndDraw();
        return;
    }

    target->Clear(panel);
    target->DrawRectangle(D2D1::RectF(0.5f, 0.5f, width - 0.5f, height - 0.5f), borderBrush.Get(),
                          1.0f);

    // Brand mark: two plates, the same geometry as the title bar.
    {
        const float plate = kMarkSize * scale * (116.0f / 256.0f);
        const float offset = kMarkSize * scale * (44.0f / 256.0f);
        const float radius = kMarkSize * scale * (32.0f / 256.0f);
        const float margin = (kMarkSize * scale - plate - offset) * 0.5f;
        const float left = kPadding * scale + margin;
        const float top = kPadding * scale + margin;
        ComPtr<ID2D1SolidColorBrush> back;
        target->CreateSolidColorBrush(theme.dark ? D2D1::ColorF(0x46527A) : D2D1::ColorF(0xBECCE8),
                                      back.GetAddressOf());
        const D2D1_GRADIENT_STOP stops[2] = {
            {0.0f, D2D1::ColorF(0x5B93FF)},
            {1.0f, D2D1::ColorF(0x2C5CE0)},
        };
        ComPtr<ID2D1GradientStopCollection> collection;
        ComPtr<ID2D1LinearGradientBrush> front;
        if (SUCCEEDED(target->CreateGradientStopCollection(stops, 2, D2D1_GAMMA_2_2,
                                                           D2D1_EXTEND_MODE_CLAMP,
                                                           collection.GetAddressOf())) &&
            collection) {
            target->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(left + offset, top + offset),
                                                    D2D1::Point2F(left + offset, top + offset + plate)),
                collection.Get(), front.GetAddressOf());
        }
        if (back) {
            target->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(left, top, left + plate, top + plate), radius, radius),
                back.Get());
        }
        if (front) {
            target->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(left + offset, top + offset, left + offset + plate,
                                              top + offset + plate),
                                  radius, radius),
                front.Get());
        }
    }

    const float textLeft = kPadding * scale + kMarkSize * scale + 14.0f * scale;
    if (state.titleFormat) {
        target->DrawTextW(L"Gyp", 3, state.titleFormat.Get(),
                          D2D1::RectF(textLeft, kPadding * scale + 1.0f * scale, width, height),
                          textBrush.Get());
    }
    if (state.versionFormat) {
        const std::wstring version = GYP_VERSION_STRING;
        target->DrawTextW(version.c_str(), static_cast<UINT32>(version.size()), state.versionFormat.Get(),
                          D2D1::RectF(textLeft, kPadding * scale + 20.0f * scale, width, height),
                          secondaryBrush.Get());
    }

    // Body text.
    if (state.bodyLayout) {
        const float bodyTop = kPadding * scale + kMarkSize * scale + 18.0f * scale;
        target->DrawTextLayout(D2D1::Point2F(kPadding * scale, bodyTop), state.bodyLayout.Get(),
                               textBrush.Get());
    }

    // OK button.
    const D2D1_RECT_F button = ButtonRect(state);
    const float radius = 7.0f * scale;
    if (state.buttonHover) {
        target->FillRoundedRectangle(D2D1::RoundedRect(button, radius, radius), accentBrush.Get());
        if (state.buttonFormat) {
            target->DrawTextW(L"\u786e\u5b9a", 2, state.buttonFormat.Get(), button,
                              panelBrush.Get());
        }
    } else {
        ComPtr<ID2D1SolidColorBrush> fill;
        target->CreateSolidColorBrush(WithAlpha(theme.hover, std::max(0.10f, theme.hover.a)),
                                      fill.GetAddressOf());
        if (fill) {
            target->FillRoundedRectangle(D2D1::RoundedRect(button, radius, radius), fill.Get());
        }
        target->DrawRoundedRectangle(D2D1::RoundedRect(button, radius, radius), borderBrush.Get(),
                                     1.0f);
        if (state.buttonFormat) {
            target->DrawTextW(L"\u786e\u5b9a", 2, state.buttonFormat.Get(), button,
                              textBrush.Get());
        }
    }

    const HRESULT hr = target->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) state.target.Reset();
}

void ConfigureFormats(AboutState& state, IDWriteFactory* dwrite, const std::wstring& body) {
    const std::wstring resolved = CurrentUiFamily();
    const wchar_t* family = resolved.empty() ? kUiFontFamily : resolved.c_str();
    const float scale = state.scale;

    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 15.0f * scale,
                             L"zh-cn", state.titleFormat.GetAddressOf());
    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, 11.5f * scale, L"zh-cn",
                             state.versionFormat.GetAddressOf());
    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, 12.5f * scale, L"zh-cn",
                             state.bodyFormat.GetAddressOf());
    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, 12.5f * scale, L"zh-cn",
                             state.buttonFormat.GetAddressOf());

    if (state.titleFormat) {
        state.titleFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    if (state.versionFormat) {
        state.versionFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    if (state.buttonFormat) {
        state.buttonFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        state.buttonFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        state.buttonFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (state.bodyFormat) {
        state.bodyFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        state.bodyFormat->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_PROPORTIONAL, 1.0f, 1.45f);
        const float bodyWidth = kWidth * scale - 2.0f * kPadding * scale;
        dwrite->CreateTextLayout(body.c_str(), static_cast<UINT32>(body.size()),
                                 state.bodyFormat.Get(), bodyWidth, 1000.0f,
                                 state.bodyLayout.GetAddressOf());
    }
}

LRESULT CALLBACK AboutProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    AboutState& state = g_about;
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        ::BeginPaint(hwnd, &ps);
        Paint(state);
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST: {
        // Free dragging: everything behaves like a title bar except the button,
        // which keeps its normal click behaviour. No resize borders.
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ::ScreenToClient(hwnd, &pt);
        const D2D1_RECT_F button = ButtonRect(state);
        if (static_cast<float>(pt.x) >= button.left && static_cast<float>(pt.x) <= button.right &&
            static_cast<float>(pt.y) >= button.top && static_cast<float>(pt.y) <= button.bottom) {
            return HTCLIENT;
        }
        return HTCAPTION;
    }
    case WM_MOUSEMOVE: {
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        const D2D1_RECT_F button = ButtonRect(state);
        const bool hover = pt.x >= button.left && pt.x <= button.right && pt.y >= button.top &&
                           pt.y <= button.bottom;
        if (hover != state.buttonHover) {
            state.buttonHover = hover;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        const D2D1_RECT_F button = ButtonRect(state);
        if (pt.x >= button.left && pt.x <= button.right && pt.y >= button.top &&
            pt.y <= button.bottom) {
            state.done = true;
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE || wParam == VK_RETURN || wParam == VK_SPACE) {
            state.done = true;
            return 0;
        }
        break;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && state.done == false) {
            // Clicking elsewhere closes the panel, like the menus do.
            state.done = true;
        }
        return 0;
    case WM_DESTROY:
        state.hwnd = nullptr;
        return 0;
    default:
        break;
    }
    return ::DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace

void ShowAboutBox(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                  const std::wstring& body) {
    if (!dwrite) return;

    if (!g_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &AboutProc;
        wc.hInstance = ::GetModuleHandleW(nullptr);
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"Gyp.AboutBox";
        ::RegisterClassExW(&wc);
        g_registered = true;
    }

    AboutState& state = g_about;
    state = AboutState();
    state.theme = &theme;
    state.scale = scale > 0.0f ? scale : 1.0f;
    ConfigureFormats(state, dwrite, body);

    float bodyHeight = 0.0f;
    if (state.bodyLayout) {
        DWRITE_TEXT_METRICS metrics{};
        if (SUCCEEDED(state.bodyLayout->GetMetrics(&metrics))) bodyHeight = metrics.height;
    }
    const int width = static_cast<int>(std::lround(kWidth * state.scale));
    const int height = static_cast<int>(std::lround(
        kPadding * state.scale + kMarkSize * state.scale + 18.0f * state.scale + bodyHeight +
        kPadding * state.scale + kButtonHeight * state.scale + kPadding * state.scale));

    RECT ownerRect{};
    if (owner && ::GetWindowRect(owner, &ownerRect)) {
        const int x = ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2;
        const int y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - height) / 2;
        HWND hwnd = ::CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"Gyp.AboutBox", L"",
                                      WS_POPUP, x, y, width, height, owner, nullptr,
                                      ::GetModuleHandleW(nullptr), nullptr);
        if (!hwnd) return;
        state.hwnd = hwnd;

        BOOL dark = theme.dark ? TRUE : FALSE;
        ::DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
        DWORD corner = 2;  // DWMWCP_ROUND
        ::DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));

        ::ShowWindow(hwnd, SW_SHOWNA);
        ::SetForegroundWindow(hwnd);
        ::SetFocus(hwnd);

        MSG msg{};
        while (!state.done && ::GetMessageW(&msg, nullptr, 0, 0)) {
            ::TranslateMessage(&msg);
            ::DispatchMessageW(&msg);
        }
        ::DestroyWindow(hwnd);
        state.target.Reset();
        if (owner) ::SetForegroundWindow(owner);
    }
}

} // namespace tb::ui
