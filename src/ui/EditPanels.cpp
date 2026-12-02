#include "EditPanels.h"

#include <d2d1.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>
#include <map>
#include <vector>
#include <wrl/client.h>

#include <wincodec.h>

#include <windowsx.h>

#include "core/AppPaths.h"
#include "ui/ContextMenu.h"
#include "ui/TextFormats.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwmapi.lib")

namespace tb::ui {

using Microsoft::WRL::ComPtr;

constexpr float kPad = 22.0f;
constexpr float kLabelH = 16.0f;
constexpr float kLabelGap = 6.0f;
constexpr float kFieldH = 36.0f;
constexpr float kFieldR = 8.0f;
constexpr float kRowGap = 14.0f;
constexpr float kIcon = 48.0f;
constexpr float kBrowseW = 84.0f;
constexpr float kBrowseH = 30.0f;
constexpr float kButtonW = 76.0f;
constexpr float kButtonH = 30.0f;
constexpr float kTop = 52.0f;

constexpr int kOkId = 3001;
constexpr int kCancelId = 3002;
constexpr int kToggleId = 3003;
constexpr int kCheckId = 3004;
constexpr int kIconId = 3005;
constexpr int kBrowseIdBase = 3100;

struct Field {
    std::wstring label;
    std::wstring value;
    HWND edit = nullptr;
    int browse = 0;      // 0 none, 1 pick file, 2 pick folder
    bool enabled = true;
    bool advanced = false;
};

// One laid-out pass: everything paint, hit-testing and child placement needs.
struct Row {
    int field = -1;
    D2D1_RECT_F label{};
    D2D1_RECT_F box{};
    D2D1_RECT_F browse{};
};

struct Layout {
    std::vector<Row> rows;
    D2D1_RECT_F icon{};
    D2D1_RECT_F toggle{};
    D2D1_RECT_F checkbox{};
    D2D1_RECT_F ok{};
    D2D1_RECT_F cancel{};
    D2D1_RECT_F errorBox{};  // reserved band for validation text
    float height = 200.0f;
};

struct Panel {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    const Theme* theme = nullptr;
    IDWriteFactory* dwrite = nullptr;
    float scale = 1.0f;
    std::wstring title;
    std::vector<Field> fields;
    std::wstring checkboxLabel;
    bool checkboxValue = false;
    std::wstring hint;
    bool showIcon = false;
    bool reserveNote = false;  // always keep one line free for hint / error
    bool toggleAdvanced = false;
    bool advancedOpen = false;
    HWND preview = nullptr;
    HICON icon = nullptr;
    std::wstring iconPath;
    std::wstring fallbackPath;
    int hover = 0;
    int keyPos = -1;      // keyboard focus over buttons when no EDIT has it
    bool accepted = false;
    bool done = false;
    HFONT font = nullptr;
    int lineHeight = 16;   // measured from the font, used to centre the native EDITs
    int leading = 0;       // tmExternalLeading, half of it is the optical offset
    float fieldFontSize = 13.0f;  // 15 DIP in the label panel
    bool caretAtEnd = false;      // label panel opens with the caret after the text
    std::wstring primaryLabel;    // 确定 / 创建 / 保存
    std::wstring placeholder;     // cue banner text for an empty field
    std::wstring error;           // validation line under the fields
    std::map<std::wstring, float> inkLeft;  // cached ink offset per note string
    bool requireText = false;     // refuse to close while the first field is empty
    HBRUSH fieldBrush = nullptr;
    HBRUSH panelBrush = nullptr;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<IDWriteTextFormat> titleFmt;
    ComPtr<IDWriteTextFormat> labelFmt;
    ComPtr<IDWriteTextFormat> bodyFmt;
    ComPtr<IDWriteTextFormat> buttonFmt;
    float width = 460.0f;
};

Panel g_panel;
bool g_registered = false;

bool Visible(const Panel& p, const Field& f) { return !f.advanced || p.advancedOpen; }

// ------------------------------------------------------------------ layout --

Layout BuildLayout(const Panel& p) {
    Layout out;
    const float s = p.scale;
    const float left = kPad;
    const float right = p.width - kPad;
    float y = kTop;

    // Header: icon on the left, first field beside/below it.
    if (p.showIcon) {
        out.icon = D2D1::RectF(left * s, y * s, (left + kIcon) * s, (y + kIcon) * s);
    }

    bool togglePlaced = false;
    for (size_t i = 0; i < p.fields.size(); ++i) {
        const Field& f = p.fields[i];
        if (f.advanced && p.toggleAdvanced && !togglePlaced) {
            out.toggle = D2D1::RectF(left * s, y * s, right * s, (y + 24.0f) * s);
            y += 24.0f + 8.0f;
            togglePlaced = true;
        }
        if (!Visible(p, f)) continue;

        Row row;
        row.field = static_cast<int>(i);

        float fieldLeft = left;
        if (p.showIcon && i == 0) {
            fieldLeft = left + kIcon + 16.0f;
            row.label = D2D1::RectF(fieldLeft * s, (y - 2.0f) * s, right * s, (y + 14.0f) * s);
            row.box = D2D1::RectF(fieldLeft * s, (y + 20.0f) * s, right * s, (y + 20.0f + kFieldH) * s);
            y += 20.0f + kFieldH + 22.0f;
        } else {
            row.label = D2D1::RectF(left * s, y * s, right * s, (y + kLabelH) * s);
            const float boxTop = y + kLabelH + kLabelGap;
            const float boxRight = f.browse != 0 ? right - kBrowseW - 10.0f : right;
            row.box = D2D1::RectF(left * s, boxTop * s, boxRight * s, (boxTop + kFieldH) * s);
            if (f.browse != 0) {
                const float bw = std::min(kBrowseW, right - left);
                row.browse = D2D1::RectF((right - bw) * s, (boxTop + (kFieldH - kBrowseH) * 0.5f) * s,
                                         right * s, (boxTop + (kFieldH + kBrowseH) * 0.5f) * s);
            }
            y = boxTop + kFieldH + kRowGap;
        }
        out.rows.push_back(row);
    }

    if (p.toggleAdvanced && !togglePlaced) {
        out.toggle = D2D1::RectF(left * s, y * s, right * s, (y + 24.0f) * s);
        y += 24.0f + 8.0f;
    }

    // One reserved note line: hint and validation text share it, so the buttons
    // never move when an error appears or clears.
    if (p.reserveNote || !p.hint.empty() || !p.error.empty()) {
        const float noteTop = y + 6.0f;
        out.errorBox = D2D1::RectF(left * s, noteTop * s, right * s, (noteTop + 20.0f) * s);
        y = noteTop + 20.0f + 16.0f;
    }

    if (!p.checkboxLabel.empty() && (!p.toggleAdvanced || p.advancedOpen)) {
        out.checkbox = D2D1::RectF(left * s, y * s, right * s, (y + 24.0f) * s);
        y += 24.0f + 10.0f;
    }

    y += 8.0f;
    const float bx = kButtonW;
    out.cancel = D2D1::RectF((right - bx) * s, y * s, right * s, (y + kButtonH) * s);
    out.ok = D2D1::RectF((right - bx * 2.0f - 10.0f) * s, y * s, (right - bx - 10.0f) * s,
                         (y + kButtonH) * s);
    out.height = y + kButtonH + kPad;
    return out;
}

D2D1_RECT_F HintRect(const Panel& p, const Layout& layout) {
    const float s = p.scale;
    float y = kTop;
    if (!layout.rows.empty()) {
        const Row& last = layout.rows.back();
        y = last.box.bottom / s + 6.0f;
    }
    return D2D1::RectF(kPad * s, y * s, (p.width - kPad) * s, (y + 18.0f) * s);
}

// Distance from the text origin to the first glyph's leftmost ink. CJK glyphs
// carry a few DIP of side bearing, which is why a plain left-aligned run looks
// inset compared with the field border.
// Renders the run offscreen once and reads back the first column that has ink.
// Exact for any font, size and DPI; GDI side bearings drift from DirectWrite.
float MeasureInkLeft(Panel& p, const std::wstring& text);

float FirstInkBearing(HFONT font, wchar_t first) {
    if (!font || first == 0) return 0.0f;
    HDC dc = ::GetDC(nullptr);
    if (!dc) return 0.0f;
    HGDIOBJ old = ::SelectObject(dc, font);
    GLYPHMETRICS metrics{};
    MAT2 identity{};
    identity.eM11.value = 1;
    identity.eM22.value = 1;
    float bearing = 0.0f;
    const DWORD size = ::GetGlyphOutlineW(dc, static_cast<UINT>(first), GGO_METRICS, &metrics, 0,
                                          nullptr, &identity);
    if (size != GDI_ERROR) bearing = static_cast<float>(metrics.gmptGlyphOrigin.x);
    ::SelectObject(dc, old);
    ::ReleaseDC(nullptr, dc);
    return bearing;
}

float MeasureInkLeft(Panel& p, const std::wstring& text) {
    if (!p.dwrite || !p.bodyFmt || text.empty() || !p.d2d) return 0.0f;
    auto cached = p.inkLeft.find(text);
    if (cached != p.inkLeft.end()) return cached->second;

    const UINT32 width = 96;
    const UINT32 height = 32;
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
    if (FAILED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(wic.GetAddressOf()))) ||
        !wic) {
        return 0.0f;
    }
    Microsoft::WRL::ComPtr<IWICBitmap> bitmap;
    if (FAILED(wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA,
                                 WICBitmapCacheOnDemand, bitmap.GetAddressOf())) ||
        !bitmap) {
        return 0.0f;
    }
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> target;
    if (FAILED(p.d2d->CreateWicBitmapRenderTarget(
            bitmap.Get(), D2D1::RenderTargetProperties(), target.GetAddressOf())) ||
        !target) {
        return 0.0f;
    }
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> ink;
    target->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1.0f), ink.GetAddressOf());
    float left = 0.0f;
    if (ink) {
        target->BeginDraw();
        target->Clear(D2D1::ColorF(0, 0.0f));
        target->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), p.bodyFmt.Get(),
                          D2D1::RectF(0.0f, 0.0f, static_cast<float>(width),
                                      static_cast<float>(height)),
                          ink.Get());
        target->EndDraw();

        std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4, 0);
        const WICRect area{0, 0, static_cast<INT>(width), static_cast<INT>(height)};
        if (SUCCEEDED(bitmap->CopyPixels(&area, width * 4, static_cast<UINT>(pixels.size()),
                                         pixels.data()))) {
            for (UINT32 x = 0; x < width && left == 0.0f; ++x) {
                for (UINT32 y = 0; y < height; ++y) {
                    const size_t offset = (static_cast<size_t>(y) * width + x) * 4;
                    if (pixels[offset + 3] > 12) {
                        left = static_cast<float>(x);
                        break;
                    }
                }
            }
        }
    }
    p.inkLeft[text] = left;
    return left;
}

bool Inside(const D2D1_RECT_F& rect, POINT pt) {
    return pt.x >= rect.left && pt.x <= rect.right && pt.y >= rect.top && pt.y <= rect.bottom;
}

// ------------------------------------------------------------------- icon ---

void RefreshIcon(Panel& p) {
    if (!p.preview) return;
    std::wstring path = p.iconPath;
    if (path.empty()) path = p.fallbackPath;
    HICON icon = nullptr;
    if (!path.empty()) {
        SHFILEINFOW info{};
        if (::SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON)) {
            icon = info.hIcon;
        }
    }
    if (p.icon) {
        ::DestroyIcon(p.icon);
        p.icon = nullptr;
    }
    p.icon = icon;
    ::SendMessageW(p.preview, STM_SETICON, reinterpret_cast<WPARAM>(icon), 0);
}

// ------------------------------------------------------------------ paint ---

void Paint(Panel& p) {
    if (!p.hwnd || !p.theme) return;
    RECT client{};
    ::GetClientRect(p.hwnd, &client);
    const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(std::max<LONG>(1, client.right)),
                                         static_cast<UINT32>(std::max<LONG>(1, client.bottom)));
    if (!p.d2d) ::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, p.d2d.GetAddressOf());
    if (!p.target && p.d2d) {
        p.d2d->CreateHwndRenderTarget(D2D1::RenderTargetProperties(),
                                      D2D1::HwndRenderTargetProperties(p.hwnd, size),
                                      p.target.GetAddressOf());
    }
    if (p.target) {
        const D2D1_SIZE_U current = p.target->GetPixelSize();
        if (current.width != size.width || current.height != size.height) {
            if (FAILED(p.target->Resize(&size))) p.target.Reset();
        }
    }
    if (!p.target) return;

    ID2D1HwndRenderTarget* t = p.target.Get();
    t->BeginDraw();
    const float s = p.scale;
    const Theme& th = *p.theme;
    const Layout layout = BuildLayout(p);
    const float width = static_cast<float>(client.right);

    ComPtr<ID2D1SolidColorBrush> panelB, borderB, textB, subB, accentB, fieldB;
    const D2D1_COLOR_F panelColour = th.glass ? th.menuFill : th.menuBackground;
    t->CreateSolidColorBrush(panelColour, panelB.GetAddressOf());
    t->CreateSolidColorBrush(th.menuBorder, borderB.GetAddressOf());
    t->CreateSolidColorBrush(th.text, textB.GetAddressOf());
    t->CreateSolidColorBrush(th.textSecondary, subB.GetAddressOf());
    t->CreateSolidColorBrush(th.accent, accentB.GetAddressOf());
    t->CreateSolidColorBrush(th.inputBackground, fieldB.GetAddressOf());
    if (!panelB || !borderB || !textB || !subB || !accentB || !fieldB) {
        t->EndDraw();
        return;
    }

    t->Clear(panelColour);
    t->DrawRectangle(D2D1::RectF(0.5f, 0.5f, width - 0.5f,
                                 static_cast<float>(client.bottom) - 0.5f),
                     borderB.Get(), 1.0f);

    if (p.titleFmt) {
        t->DrawTextW(p.title.c_str(), static_cast<UINT32>(p.title.size()), p.titleFmt.Get(),
                     D2D1::RectF(kPad * s, 18 * s, width, 42 * s), textB.Get());
    }

    // Icon frame above the name field.
    if (p.showIcon) {
        t->FillRoundedRectangle(D2D1::RoundedRect(layout.icon, 10.0f * s, 10.0f * s), fieldB.Get());
        t->DrawRoundedRectangle(D2D1::RoundedRect(layout.icon, 10.0f * s, 10.0f * s),
                                p.hover == kIconId ? accentB.Get() : borderB.Get(), 1.0f);

        // Pencil badge: the whole tile opens 「更换图标 / 恢复默认图标」.
        const float badge = 18.0f * s;
        const D2D1_RECT_F dot =
            D2D1::RectF(layout.icon.right - badge + 2.0f * s, layout.icon.bottom - badge + 2.0f * s,
                        layout.icon.right + 2.0f * s, layout.icon.bottom + 2.0f * s);
        t->FillEllipse(D2D1::Ellipse(D2D1::Point2F((dot.left + dot.right) * 0.5f,
                                                   (dot.top + dot.bottom) * 0.5f),
                                     badge * 0.5f, badge * 0.5f),
                       panelB.Get());
        t->DrawEllipse(D2D1::Ellipse(D2D1::Point2F((dot.left + dot.right) * 0.5f,
                                                   (dot.top + dot.bottom) * 0.5f),
                                     badge * 0.5f, badge * 0.5f),
                       borderB.Get(), 1.0f);
        const float cx = (dot.left + dot.right) * 0.5f;
        const float cy = (dot.top + dot.bottom) * 0.5f;
        t->DrawLine(D2D1::Point2F(cx - 3.0f * s, cy + 3.0f * s), D2D1::Point2F(cx + 3.0f * s, cy - 3.0f * s),
                    subB.Get(), 1.6f * s);
        t->DrawLine(D2D1::Point2F(cx - 3.6f * s, cy + 3.6f * s), D2D1::Point2F(cx - 1.4f * s, cy + 3.6f * s),
                    subB.Get(), 1.4f * s);
    }

    for (const Row& row : layout.rows) {
        const Field& f = p.fields[static_cast<size_t>(row.field)];
        t->DrawTextW(f.label.c_str(), static_cast<UINT32>(f.label.size()), p.labelFmt.Get(),
                     row.label, subB.Get());

        const bool focused = f.edit && ::GetFocus() == f.edit;
        // The field that failed validation keeps a quiet red rim.
        const bool invalid = !p.error.empty() && &f == &p.fields.front();
        t->FillRoundedRectangle(D2D1::RoundedRect(row.box, kFieldR * s, kFieldR * s), fieldB.Get());
        if (invalid) {
            ComPtr<ID2D1SolidColorBrush> warn;
            t->CreateSolidColorBrush(th.danger, warn.GetAddressOf());
            if (warn) {
                t->DrawRoundedRectangle(D2D1::RoundedRect(row.box, kFieldR * s, kFieldR * s),
                                        warn.Get(), 1.0f);
            }
        } else {
            t->DrawRoundedRectangle(D2D1::RoundedRect(row.box, kFieldR * s, kFieldR * s),
                                    focused ? accentB.Get() : borderB.Get(),
                                    focused ? 1.15f * s : 1.0f);
        }

        if (f.browse != 0) {
            const bool hot = p.hover == kBrowseIdBase + row.field;
            t->FillRoundedRectangle(D2D1::RoundedRect(row.browse, 8.0f * s, 8.0f * s), fieldB.Get());
            t->DrawRoundedRectangle(D2D1::RoundedRect(row.browse, 8.0f * s, 8.0f * s),
                                    hot ? accentB.Get() : borderB.Get(), 1.0f);
            const wchar_t* label = f.browse == 2   ? L"\u9009\u62e9\u6587\u4ef6\u5939"
                                   : f.browse == 3 ? L"\u9009\u62e9"
                                                   : L"\u9009\u62e9\u6587\u4ef6";
            const UINT32 len = f.browse == 2 ? 5 : (f.browse == 3 ? 2 : 4);
            t->DrawTextW(label, len, p.buttonFmt.Get(), row.browse,
                         hot ? accentB.Get() : textB.Get());
        }
    }

    if (!p.hint.empty() && p.error.empty() && p.bodyFmt) {
        const float bearing = MeasureInkLeft(p, p.hint);
        const D2D1_RECT_F band = D2D1::RectF(layout.errorBox.left - bearing, layout.errorBox.top,
                                             layout.errorBox.right, layout.errorBox.bottom);
        t->DrawTextW(p.hint.c_str(), static_cast<UINT32>(p.hint.size()), p.bodyFmt.Get(), band,
                     subB.Get());
    }

    if (!p.error.empty() && p.bodyFmt) {
        // Validation text: same 12.5 DIP regular face as the hint, a soft deep red
        // in light mode; the 5 DIP bearing keeps its ink on the field border.
        ComPtr<ID2D1SolidColorBrush> warn;
        const D2D1_COLOR_F warnColour =
            th.dark ? ColorFromHex(0xFF9AA6) : ColorFromHex(0xB42336);
        t->CreateSolidColorBrush(warnColour, warn.GetAddressOf());
        if (warn) {
            const float bearing = MeasureInkLeft(p, p.error);
            const D2D1_RECT_F band = D2D1::RectF(layout.errorBox.left - bearing,
                                                 layout.errorBox.top, layout.errorBox.right,
                                                 layout.errorBox.bottom);
            t->DrawTextW(p.error.c_str(), static_cast<UINT32>(p.error.size()), p.bodyFmt.Get(), band,
                         warn.Get());
        }
    }

    // 「高级选项」 toggle.
    // Thin ring for keyboard focus on non-EDIT controls.
    const auto keyRing = [&](const D2D1_RECT_F& rect) {
        if (p.keyPos == 0) return;
        t->DrawRoundedRectangle(D2D1::RoundedRect(rect, 8.0f * s, 8.0f * s), accentB.Get(),
                                1.2f * s);
    };

    if (p.toggleAdvanced) {
        if (p.hover == kToggleId || p.keyPos == kToggleId) {
            ComPtr<ID2D1SolidColorBrush> hot;
            t->CreateSolidColorBrush(th.hover, hot.GetAddressOf());
            if (hot) {
                t->FillRoundedRectangle(D2D1::RoundedRect(layout.toggle, 6.0f * s, 6.0f * s),
                                        hot.Get());
            }
        }
        const float cx = layout.toggle.left + 8.0f * s;
        const float cy = (layout.toggle.top + layout.toggle.bottom) * 0.5f;
        if (p.advancedOpen) {
            t->DrawLine(D2D1::Point2F(cx - 4.0f * s, cy - 2.0f * s), D2D1::Point2F(cx, cy + 3.0f * s),
                        subB.Get(), 1.7f * s);
            t->DrawLine(D2D1::Point2F(cx, cy + 3.0f * s), D2D1::Point2F(cx + 4.0f * s, cy - 2.0f * s),
                        subB.Get(), 1.7f * s);
        } else {
            t->DrawLine(D2D1::Point2F(cx - 2.0f * s, cy - 4.0f * s), D2D1::Point2F(cx + 3.0f * s, cy),
                        subB.Get(), 1.7f * s);
            t->DrawLine(D2D1::Point2F(cx + 3.0f * s, cy), D2D1::Point2F(cx - 2.0f * s, cy + 4.0f * s),
                        subB.Get(), 1.7f * s);
        }
        t->DrawTextW(L"\u9ad8\u7ea7\u9009\u9879", 4, p.bodyFmt.Get(),
                     D2D1::RectF(layout.toggle.left + 20.0f * s, layout.toggle.top,
                                 layout.toggle.right, layout.toggle.bottom),
                     textB.Get());
    }

    // Checkbox.
    if (!p.checkboxLabel.empty() && (!p.toggleAdvanced || p.advancedOpen)) {
        const float box = 16.0f * s;
        const float top = (layout.checkbox.top + layout.checkbox.bottom) * 0.5f - box * 0.5f;
        const D2D1_RECT_F rect = D2D1::RectF(layout.checkbox.left + 1.0f * s, top,
                                             layout.checkbox.left + 1.0f * s + box, top + box);
        if (p.checkboxValue) {
            t->FillRoundedRectangle(D2D1::RoundedRect(rect, 4.0f * s, 4.0f * s), accentB.Get());
            const float cx = (rect.left + rect.right) * 0.5f;
            const float cy = (rect.top + rect.bottom) * 0.5f;
            t->DrawLine(D2D1::Point2F(cx - 3.6f * s, cy + 0.2f * s),
                        D2D1::Point2F(cx - 1.0f * s, cy + 2.8f * s), panelB.Get(), 1.7f * s);
            t->DrawLine(D2D1::Point2F(cx - 1.0f * s, cy + 2.8f * s),
                        D2D1::Point2F(cx + 3.8f * s, cy - 2.8f * s), panelB.Get(), 1.7f * s);
        } else {
            t->DrawRoundedRectangle(D2D1::RoundedRect(rect, 4.0f * s, 4.0f * s), borderB.Get(),
                                    1.2f * s);
        }
        t->DrawTextW(p.checkboxLabel.c_str(), static_cast<UINT32>(p.checkboxLabel.size()),
                     p.bodyFmt.Get(),
                     D2D1::RectF(rect.right + 10.0f * s, layout.checkbox.top, layout.checkbox.right,
                                 layout.checkbox.bottom),
                     textB.Get());
    }

    // Buttons.
    const auto button = [&](const D2D1_RECT_F& rect, const wchar_t* text, UINT32 len, bool primary,
                            bool hot) {
        if (primary) {
            if (th.jelly) {
                // 冰果冻 primary button: jelly gradient with a bright upper edge.
                ComPtr<ID2D1GradientStopCollection> stops;
                const D2D1_GRADIENT_STOP btnStops[2] = {
                    {0.0f, hot ? ColorWithAlpha(th.jellyBtnTop, 1.0f) : th.jellyBtnTop},
                    {1.0f, th.jellyBtnBottom},
                };
                if (SUCCEEDED(t->CreateGradientStopCollection(btnStops, 2, D2D1_GAMMA_2_2,
                                                             D2D1_EXTEND_MODE_CLAMP,
                                                             stops.GetAddressOf())) &&
                    stops) {
                    ComPtr<ID2D1LinearGradientBrush> body;
                    if (SUCCEEDED(t->CreateLinearGradientBrush(
                            D2D1::LinearGradientBrushProperties(
                                D2D1::Point2F(0.0f, rect.top), D2D1::Point2F(0.0f, rect.bottom)),
                            stops.Get(), body.GetAddressOf())) &&
                        body) {
                        t->FillRoundedRectangle(D2D1::RoundedRect(rect, 8.0f * s, 8.0f * s),
                                                body.Get());
                    }
                }
                ComPtr<ID2D1SolidColorBrush> sheenB;
                if (SUCCEEDED(t->CreateSolidColorBrush(th.glassSheen, sheenB.GetAddressOf())) &&
                    sheenB) {
                    const D2D1_ROUNDED_RECT top = D2D1::RoundedRect(
                        D2D1::RectF(rect.left + 7.0f * s, rect.top + 0.8f * s,
                                    rect.right - 7.0f * s, rect.top + 2.6f * s),
                        1.5f * s, 1.5f * s);
                    t->FillRoundedRectangle(top, sheenB.Get());
                }
                ComPtr<ID2D1SolidColorBrush> rimB;
                if (SUCCEEDED(t->CreateSolidColorBrush(th.jellyEdge, rimB.GetAddressOf())) && rimB) {
                    t->DrawRoundedRectangle(D2D1::RoundedRect(rect, 8.0f * s, 8.0f * s), rimB.Get(),
                                            1.0f);
                }
                if (p.buttonFmt) t->DrawTextW(text, len, p.buttonFmt.Get(), rect, textB.Get());
            } else {
                t->FillRoundedRectangle(D2D1::RoundedRect(rect, 8.0f * s, 8.0f * s), accentB.Get());
                if (p.buttonFmt) t->DrawTextW(text, len, p.buttonFmt.Get(), rect, panelB.Get());
            }
        } else {
            t->FillRoundedRectangle(D2D1::RoundedRect(rect, 8.0f * s, 8.0f * s), fieldB.Get());
            t->DrawRoundedRectangle(D2D1::RoundedRect(rect, 8.0f * s, 8.0f * s),
                                    hot ? accentB.Get() : borderB.Get(), 1.0f);
            if (p.buttonFmt) t->DrawTextW(text, len, p.buttonFmt.Get(), rect, textB.Get());
        }
    };
    button(layout.cancel, L"\u53d6\u6d88", 2, false, p.hover == kCancelId);
    if (!p.primaryLabel.empty()) {
        button(layout.ok, p.primaryLabel.c_str(), static_cast<UINT32>(p.primaryLabel.size()), true,
               p.hover == kOkId);
    } else {
        button(layout.ok, L"\u786e\u5b9a", 2, true, p.hover == kOkId);
    }

    if (p.keyPos == kCancelId) keyRing(layout.cancel);
    if (p.keyPos == kOkId) keyRing(layout.ok);

    const HRESULT hr = t->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) p.target.Reset();
}

// ------------------------------------------------------------- child edits --

std::vector<int> Focusables(const Panel& p) {
    std::vector<int> order;
    for (size_t i = 0; i < p.fields.size(); ++i) {
        const Field& field = p.fields[i];
        if (!Visible(p, field)) continue;
        if (field.edit && field.enabled) order.push_back(static_cast<int>(i));
        if (field.browse != 0 && field.enabled) order.push_back(100 + static_cast<int>(i));
    }
    if (p.toggleAdvanced) order.push_back(kToggleId);
    if (!p.checkboxLabel.empty() && (!p.toggleAdvanced || p.advancedOpen)) order.push_back(kCheckId);
    order.push_back(kOkId);
    order.push_back(kCancelId);
    return order;
}

void MoveKeyFocus(Panel& p, bool backwards) {
    const std::vector<int> order = Focusables(p);
    if (order.empty()) return;
    int current = -1;
    for (size_t i = 0; i < order.size(); ++i) {
        if (order[i] == p.keyPos) current = static_cast<int>(i);
    }
    const int step = backwards ? -1 : 1;
    const int next = (current + step + static_cast<int>(order.size())) %
                     static_cast<int>(order.size());
    p.keyPos = order[static_cast<size_t>(next)];
    if (p.keyPos < 100 && p.fields[static_cast<size_t>(p.keyPos)].edit) {
        ::SetFocus(p.fields[static_cast<size_t>(p.keyPos)].edit);
        ::SendMessageW(p.fields[static_cast<size_t>(p.keyPos)].edit, EM_SETSEL, 0, -1);
    } else {
        ::SetFocus(p.hwnd);
    }
    ::InvalidateRect(p.hwnd, nullptr, FALSE);
}

void PlaceEdits(Panel& p) {
    const Layout layout = BuildLayout(p);
    for (const Row& row : layout.rows) {
        Field& f = p.fields[static_cast<size_t>(row.field)];
        if (!f.edit) continue;
        const float s = p.scale;
        // Height follows the real font metrics, then the control is centred in the
        // 36 DIP frame: that keeps the selection box balanced at any DPI.
        const int boxHeight = static_cast<int>(row.box.bottom - row.box.top);
        const int editHeight = std::min(boxHeight - static_cast<int>(6.0f * s),
                                        p.lineHeight + static_cast<int>(4.0f * s));
        const int top = static_cast<int>(row.box.top) + (boxHeight - editHeight) / 2;
        const int left = static_cast<int>(row.box.left + 12.0f * s);
        const int width = static_cast<int>(std::max(
            20.0f, row.box.right - row.box.left - 24.0f * s));
        ::SetWindowPos(f.edit, nullptr, left, top, width, editHeight,
                       SWP_NOZORDER | SWP_SHOWWINDOW);
        // Centre the text line itself: the EDIT's own alignment leaves the glyphs
        // above the middle once the control is taller than the font.
        // Glyphs sit below the line box (ascent + leading), so bias upwards by the
        // measured leading to land the ink on the optical centre.
        const int textTop = p.lineHeight >= editHeight ? 0
                                                       : (editHeight - p.lineHeight) / 2 - p.leading / 2;
        RECT format{static_cast<LONG>(2.0f * s), textTop, static_cast<LONG>(width - 2.0f * s),
                    textTop + p.lineHeight};
        ::SendMessageW(f.edit, EM_SETRECTNP, 0, reinterpret_cast<LPARAM>(&format));
    }
    if (p.preview) {
        const float scale = p.scale;
        const D2D1_RECT_F frame = layout.icon;
        ::SetWindowPos(p.preview, nullptr, static_cast<int>(frame.left + 6.0f * scale),
                       static_cast<int>(frame.top + 6.0f * scale),
                       static_cast<int>(36.0f * scale), static_cast<int>(36.0f * scale),
                       SWP_NOZORDER | SWP_SHOWWINDOW);
    }
}

// ------------------------------------------------------------------- input --

void PickIntoField(Panel& p, size_t index, HWND hwnd) {
    Field& f = p.fields[index];
    std::wstring picked;
    if (f.browse == 2) {
        picked = PickPath(hwnd, true, L"\u9009\u62e9\u6587\u4ef6\u5939", nullptr);
    } else {
        picked = PickPath(hwnd, false, L"\u9009\u62e9\u6587\u4ef6", nullptr);
    }
    if (picked.empty() || !f.edit) return;
    ::SetWindowTextW(f.edit, picked.c_str());
    ::SendMessageW(f.edit, EM_SETSEL, 0, -1);
    ::SetFocus(f.edit);
}

void ShowIconMenu(Panel& p, HWND hwnd) {
    if (!p.theme) return;
    std::vector<MenuEntry> entries;
    MenuEntry pick;
    pick.label = L"\u66f4\u6362\u56fe\u6807";  // 鏇存崲鍥炬爣
    pick.id = 1;
    entries.push_back(pick);
    MenuEntry reset;
    reset.label = L"\u6062\u590d\u9ed8\u8ba4\u56fe\u6807";  // 鎭㈠榛樿鍥炬爣
    reset.id = 2;
    reset.enabled = !p.iconPath.empty();
    entries.push_back(reset);

    POINT pt{static_cast<LONG>(kPad * p.scale), static_cast<LONG>((kTop + kIcon) * p.scale)};
    ::ClientToScreen(hwnd, &pt);
    IDWriteFactory* dwrite = nullptr;
    ::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                          reinterpret_cast<IUnknown**>(&dwrite));
    const UINT_PTR choice = ShowPopupMenu(hwnd, pt, *p.theme, p.scale, dwrite, std::move(entries));
    if (dwrite) dwrite->Release();

    if (choice == 1) {
        const std::wstring picked = PickIconPath(hwnd);
        for (Field& f : p.fields) {
            if (f.browse != 3) continue;
            if (!picked.empty() && f.edit) {
                ::SetWindowTextW(f.edit, picked.c_str());
                p.iconPath = picked;
            }
        }
        RefreshIcon(p);
        ::InvalidateRect(hwnd, nullptr, TRUE);
    } else if (choice == 2) {
        for (Field& f : p.fields) {
            if (f.browse != 3) continue;
            if (f.edit) ::SetWindowTextW(f.edit, L"");
        }
        p.iconPath.clear();
        RefreshIcon(p);
        ::InvalidateRect(hwnd, nullptr, TRUE);
    }
}

void ToggleAdvanced(Panel& p) {
    p.advancedOpen = !p.advancedOpen;
    const Layout layout = BuildLayout(p);
    const int width = static_cast<int>(std::lround(p.width * p.scale));
    const int height = static_cast<int>(std::lround(layout.height * p.scale));
    ::SetWindowPos(p.hwnd, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER);
    PlaceEdits(p);
    ::InvalidateRect(p.hwnd, nullptr, TRUE);
}

LRESULT CALLBACK EditProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR) {
    if (message == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            g_panel.accepted = true;
            g_panel.done = true;
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            g_panel.done = true;
            return 0;
        }
        if (wParam == VK_TAB) {
            Panel& p = g_panel;
            // Start from the edit that owns the focus, then follow the shared order.
            for (size_t i = 0; i < p.fields.size(); ++i) {
                if (p.fields[i].edit == hwnd) p.keyPos = static_cast<int>(i);
            }
            MoveKeyFocus(p, (::GetKeyState(VK_SHIFT) & 0x8000) != 0);
            return 0;
        }
    }
    return ::DefSubclassProc(hwnd, message, wParam, lParam);
}

LRESULT CALLBACK PanelProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    Panel& p = g_panel;
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        ::BeginPaint(hwnd, &ps);
        Paint(p);
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLORSTATIC: {
        const HWND child = reinterpret_cast<HWND>(lParam);
        if (child && child == p.preview) return reinterpret_cast<LRESULT>(p.panelBrush);
    }
        [[fallthrough]];
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        if (p.theme) {
            const D2D1_COLOR_F& bg = p.theme->inputBackground;
            ::SetBkColor(dc, RGB(static_cast<int>(bg.r * 255), static_cast<int>(bg.g * 255),
                                 static_cast<int>(bg.b * 255)));
            const D2D1_COLOR_F& fg = p.theme->text;
            ::SetTextColor(dc, RGB(static_cast<int>(fg.r * 255), static_cast<int>(fg.g * 255),
                                   static_cast<int>(fg.b * 255)));
        }
        return reinterpret_cast<LRESULT>(p.fieldBrush);
    }
    case WM_MOUSEMOVE: {
        const Layout layout = BuildLayout(p);
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        int hover = 0;
        if (Inside(layout.ok, pt)) hover = kOkId;
        else if (Inside(layout.cancel, pt)) hover = kCancelId;
        else if (p.toggleAdvanced && Inside(layout.toggle, pt)) hover = kToggleId;
        else if (p.showIcon && Inside(layout.icon, pt)) hover = kIconId;
        else {
            for (const Row& row : layout.rows) {
                if (row.browse.right > row.browse.left && Inside(row.browse, pt)) {
                    hover = kBrowseIdBase + row.field;
                }
            }
        }
        if (hover != p.hover) {
            p.hover = hover;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        const Layout layout = BuildLayout(p);
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (Inside(layout.ok, pt)) {
            if (p.requireText && !p.fields.empty() && p.fields[0].edit) {
                wchar_t buffer[256] = {};
                ::GetWindowTextW(p.fields[0].edit, buffer, 256);
                std::wstring value = buffer;
                while (!value.empty() && (value.back() == L' ' || value.back() == L'\t')) value.pop_back();
                if (value.empty()) {
                    // Stay open and explain what is missing.
                    p.error = L"\u8bf7\u8f93\u5165\u5206\u7c7b\u540d\u79f0";
                    p.hint.clear();  // the error replaces the hint line
                    const Layout fresh = BuildLayout(p);
                    ::SetWindowPos(hwnd, nullptr, 0, 0,
                                   static_cast<int>(std::lround(p.width * p.scale)),
                                   static_cast<int>(std::lround(fresh.height * p.scale)),
                                   SWP_NOMOVE | SWP_NOZORDER);
                    PlaceEdits(p);
                    ::InvalidateRect(hwnd, nullptr, TRUE);
                    ::SetFocus(p.fields[0].edit);
                    return 0;
                }
            }
            p.accepted = true;
            p.done = true;
            return 0;
        }
        if (Inside(layout.cancel, pt)) {
            p.done = true;
            return 0;
        }
        if (p.toggleAdvanced && Inside(layout.toggle, pt)) {
            ToggleAdvanced(p);
            return 0;
        }
        if (p.showIcon && Inside(layout.icon, pt)) {
            ShowIconMenu(p, hwnd);
            return 0;
        }
        if (!p.checkboxLabel.empty() && (!p.toggleAdvanced || p.advancedOpen) &&
            Inside(layout.checkbox, pt)) {
            p.checkboxValue = !p.checkboxValue;
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        for (const Row& row : layout.rows) {
            if (row.browse.right > row.browse.left && Inside(row.browse, pt)) {
                PickIntoField(p, static_cast<size_t>(row.field), hwnd);
                return 0;
            }
            if (Inside(row.box, pt) && p.fields[static_cast<size_t>(row.field)].edit) {
                ::SetFocus(p.fields[static_cast<size_t>(row.field)].edit);
                return 0;
            }
        }
        return 0;
    }
    case WM_KEYDOWN: {
        const bool backwards = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (wParam == VK_TAB) {
            MoveKeyFocus(p, backwards);
            return 0;
        }
        if (wParam == VK_SPACE || wParam == VK_RETURN) {
            const Layout layout = BuildLayout(p);
            if (p.keyPos == kOkId || wParam == VK_RETURN) {
                if (p.requireText && !p.fields.empty() && p.fields[0].edit) {
                    wchar_t buffer[256] = {};
                    ::GetWindowTextW(p.fields[0].edit, buffer, 256);
                    std::wstring value = buffer;
                    while (!value.empty() &&
                           (value.back() == L' ' || value.back() == L'\t')) {
                        value.pop_back();
                    }
                    if (value.empty()) {
                        p.error = L"\u8bf7\u8f93\u5165\u5206\u7c7b\u540d\u79f0";
                        p.hint.clear();
                        const Layout fresh = BuildLayout(p);
                        ::SetWindowPos(hwnd, nullptr, 0, 0,
                                       static_cast<int>(std::lround(p.width * p.scale)),
                                       static_cast<int>(std::lround(fresh.height * p.scale)),
                                       SWP_NOMOVE | SWP_NOZORDER);
                        PlaceEdits(p);
                        ::SetFocus(p.fields[0].edit);
                        ::InvalidateRect(hwnd, nullptr, TRUE);
                        return 0;
                    }
                }
                p.accepted = true;
                p.done = true;
                return 0;
            }
            if (p.keyPos == kCancelId) {
                p.done = true;
                return 0;
            }
            if (p.keyPos == kToggleId) {
                p.advancedOpen = !p.advancedOpen;
                const Layout fresh = BuildLayout(p);
                ::SetWindowPos(hwnd, nullptr, 0, 0,
                               static_cast<int>(std::lround(p.width * p.scale)),
                               static_cast<int>(std::lround(fresh.height * p.scale)),
                               SWP_NOMOVE | SWP_NOZORDER);
                PlaceEdits(p);
                ::InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            if (p.keyPos == kCheckId) {
                p.checkboxValue = !p.checkboxValue;
                ::InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (p.keyPos >= 100 && p.keyPos < 100 + static_cast<int>(p.fields.size())) {
                PickIntoField(p, static_cast<size_t>(p.keyPos - 100), hwnd);
                ::InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            (void)layout;
            return 0;
        }
        break;
    }
    case WM_COMMAND: {
        // EN_CHANGE from a field: a real name clears the validation state.
        if (HIWORD(wParam) == EN_CHANGE && !p.error.empty() && !p.fields.empty() &&
            p.fields[0].edit) {
            wchar_t buffer[256] = {};
            ::GetWindowTextW(p.fields[0].edit, buffer, 256);
            std::wstring value = buffer;
            while (!value.empty() && (value.back() == L' ' || value.back() == L'\t')) {
                value.pop_back();
            }
            if (!value.empty()) {
                p.error.clear();
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    }
    case WM_ACTIVATE:
        // Switching to another application must not throw the edits away: the
        // panel stays alive so the user can copy a path and come back.
        if (LOWORD(wParam) != WA_INACTIVE) {
            ::SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0,
                           SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return 0;
    case WM_DESTROY:
        p.hwnd = nullptr;
        return 0;
    default:
        break;
    }
    return ::DefWindowProcW(hwnd, message, wParam, lParam);
}

void ConfigureFormats(Panel& p, IDWriteFactory* dwrite) {
    const std::wstring resolved = CurrentUiFamily();
    const wchar_t* family = resolved.empty() ? kUiFontFamily : resolved.c_str();
    const float s = p.scale;
    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, 14.0f * s, L"zh-cn",
                             p.titleFmt.GetAddressOf());
    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, 11.5f * s, L"zh-cn",
                             p.labelFmt.GetAddressOf());
    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, 12.5f * s, L"zh-cn",
                             p.bodyFmt.GetAddressOf());
    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, 12.0f * s, L"zh-cn",
                             p.buttonFmt.GetAddressOf());

    for (IDWriteTextFormat* format : {p.labelFmt.Get(), p.bodyFmt.Get(), p.titleFmt.Get()}) {
        if (!format) continue;
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }
    if (p.buttonFmt) {
        p.buttonFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        p.buttonFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        p.buttonFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
}

bool RunPanel(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale, Panel& caller) {
    if (!dwrite || !owner) return false;
    g_panel = caller;
    Panel& p = g_panel;

    if (!g_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &PanelProc;
        wc.hInstance = ::GetModuleHandleW(nullptr);
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"Gyp.EditPanel";
        ::RegisterClassExW(&wc);
        g_registered = true;
    }

    p.owner = owner;
    p.theme = &theme;
    p.dwrite = dwrite;
    p.scale = scale > 0.0f ? scale : 1.0f;
    ConfigureFormats(p, dwrite);

    const Layout layout = BuildLayout(p);
    const int width = static_cast<int>(std::lround(p.width * p.scale));
    const int height = static_cast<int>(std::lround(layout.height * p.scale));

    RECT ownerRect{};
    ::GetWindowRect(owner, &ownerRect);
    const int x = ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2;
    const int y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - height) / 2;

    HWND hwnd = ::CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"Gyp.EditPanel", L"",
                                  WS_POPUP | WS_CLIPCHILDREN, x, y, width, height, owner, nullptr,
                                  ::GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return false;
    p.hwnd = hwnd;

    BOOL dark = theme.dark ? TRUE : FALSE;
    ::DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    DWORD corner = 2;
    ::DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));

    const D2D1_COLOR_F& fieldColour = theme.inputBackground;
    p.fieldBrush = ::CreateSolidBrush(RGB(static_cast<int>(fieldColour.r * 255),
                                          static_cast<int>(fieldColour.g * 255),
                                          static_cast<int>(fieldColour.b * 255)));
    const D2D1_COLOR_F& panelColour = theme.glass ? theme.menuFill : theme.menuBackground;
    p.panelBrush = ::CreateSolidBrush(RGB(static_cast<int>(panelColour.r * 255),
                                          static_cast<int>(panelColour.g * 255),
                                          static_cast<int>(panelColour.b * 255)));

    const std::wstring face = UiFontFaceForGdi();
    p.font = ::CreateFontW(-static_cast<int>(std::lround(p.fieldFontSize * p.scale)), 0, 0, 0,
                           FW_NORMAL,
                           FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                           face.empty() ? kUiFontFamily : face.c_str());

    {
        HDC dc = ::GetDC(hwnd);
        if (dc) {
            HGDIOBJ oldFont = ::SelectObject(dc, p.font);
            TEXTMETRICW metrics{};
            if (::GetTextMetricsW(dc, &metrics)) {
                p.lineHeight = metrics.tmHeight;
                p.leading = metrics.tmExternalLeading;
            }
            ::SelectObject(dc, oldFont);
            ::ReleaseDC(hwnd, dc);
        }
    }

    if (p.showIcon) {
        p.preview = ::CreateWindowExW(0, L"STATIC", nullptr,
                                      WS_CHILD | WS_VISIBLE | SS_ICON | SS_CENTERIMAGE, 0, 0, 36,
                                      36, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(9001)),
                                      ::GetModuleHandleW(nullptr), nullptr);
    }

    for (size_t i = 0; i < p.fields.size(); ++i) {
        // A multiline EDIT lets us place the text rectangle exactly; the subclass
        // swallows Enter/Tab so it still behaves like a single-line field.
        HWND edit = ::CreateWindowExW(0, L"EDIT", p.fields[i].value.c_str(),
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE |
                                          ES_AUTOHSCROLL | ES_LEFT,
                                      0, 0, 10, 10, hwnd,
                                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(3200 + i)),
                                      ::GetModuleHandleW(nullptr), nullptr);
        if (!edit) continue;
        ::SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(p.font), TRUE);
        if (!p.placeholder.empty()) {
            ::SendMessageW(edit, 0x1501 /*EM_SETCUEBANNER*/, TRUE,
                           reinterpret_cast<LPARAM>(p.placeholder.c_str()));
        }
        ::SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                       MAKELPARAM(static_cast<int>(4 * p.scale), static_cast<int>(4 * p.scale)));
        ::SetWindowSubclass(edit, &EditProc, 3200 + i, 0);
        if (!p.fields[i].enabled) ::EnableWindow(edit, FALSE);
        p.fields[i].edit = edit;
    }

    PlaceEdits(p);
    RefreshIcon(p);

    ::ShowWindow(hwnd, SW_SHOWNA);
    ::SetForegroundWindow(hwnd);
    if (!p.fields.empty() && p.fields[0].edit) {
        ::SetFocus(p.fields[0].edit);
        if (p.caretAtEnd) {
            const int end = ::GetWindowTextLengthW(p.fields[0].edit);
            ::SendMessageW(p.fields[0].edit, EM_SETSEL, end, end);
        } else {
            ::SendMessageW(p.fields[0].edit, EM_SETSEL, 0, -1);
        }
    } else {
        ::SetFocus(hwnd);
    }

    MSG msg{};
    while (!p.done && ::GetMessageW(&msg, nullptr, 0, 0)) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    if (p.accepted) {
        for (size_t i = 0; i < p.fields.size(); ++i) {
            if (!p.fields[i].edit) continue;
            const int length = ::GetWindowTextLengthW(p.fields[i].edit);
            std::wstring text(static_cast<size_t>(length) + 1, L'\0');
            ::GetWindowTextW(p.fields[i].edit, text.data(), length + 1);
            text.resize(static_cast<size_t>(length));
            p.fields[i].value = text;
        }
    }

    ::DestroyWindow(hwnd);
    p.target.Reset();
    if (p.icon) {
        ::DestroyIcon(p.icon);
        p.icon = nullptr;
    }
    if (p.font) ::DeleteObject(p.font);
    if (p.fieldBrush) ::DeleteObject(p.fieldBrush);
    if (p.panelBrush) ::DeleteObject(p.panelBrush);
    ::SetForegroundWindow(owner);
    caller = p;
    return p.accepted;
}

bool RunLabelPanelImpl(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                       const std::wstring& current, std::wstring& value) {
    Panel p;
    p.title = L"\u91cd\u547d\u540d\u5206\u7c7b";  // 重命名分类
    p.primaryLabel = L"\u4fdd\u5b58";              // 保存
    p.width = 400.0f;
    p.fieldFontSize = 15.0f;  // the name is the only thing to read here
    p.caretAtEnd = true;
    p.fields.push_back({L"\u540d\u79f0", current, nullptr, 0, true, false});

    const bool ok = RunPanel(owner, dwrite, theme, scale, p);
    if (!ok || p.fields.empty()) return false;
    std::wstring trimmed = p.fields[0].value;
    while (!trimmed.empty() && (trimmed.back() == L' ' || trimmed.back() == L'\t')) trimmed.pop_back();
    if (trimmed.empty()) return false;
    value = trimmed;
    return true;
}

bool RunCreatePanelImpl(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                        std::wstring& value) {
    Panel p;
    p.title = L"\u65b0\u5efa\u5206\u7c7b";           // 新建分类
    p.primaryLabel = L"\u521b\u5efa";                 // 创建
    p.placeholder = L"\u8f93\u5165\u5206\u7c7b\u540d\u79f0";  // 输入分类名称
    p.width = 400.0f;
    p.fieldFontSize = 15.0f;
    p.requireText = true;
    // Visible hint: the cue banner only appears once the field loses focus.
    p.hint = L"\u8f93\u5165\u5206\u7c7b\u540d\u79f0\uff0c\u6309\u56de\u8f66\u521b\u5efa";
    p.reserveNote = true;  // the buttons sit below this line in both states
    p.fields.push_back({L"\u540d\u79f0", L"", nullptr, 0, true, false});

    const bool ok = RunPanel(owner, dwrite, theme, scale, p);
    if (!ok || p.fields.empty()) return false;
    std::wstring trimmed = p.fields[0].value;
    while (!trimmed.empty() && (trimmed.back() == L' ' || trimmed.back() == L'\t')) trimmed.pop_back();
    if (trimmed.empty()) return false;
    value = std::move(trimmed);
    return true;
}

bool RunItemPanelImpl(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                      const Item& item, ItemEditValues& values) {
    Panel p;
    p.title = L"\u7f16\u8f91\u5feb\u6377\u65b9\u5f0f";
    p.width = 520.0f;
    p.showIcon = true;
    p.toggleAdvanced = true;

    const bool link = item.IsLink();
    if (link) {
        p.hint = L"\u8be5\u9879\u76ee\u662f .lnk \u5feb\u6377\u65b9\u5f0f\uff0c\u76ee\u6807\u7531"
                 L"\u5b83\u672c\u8eab\u51b3\u5b9a\uff0c\u8fd9\u91cc\u4e0d\u53ef\u4fee\u6539\u3002";
    }

    std::wstring targetLabel = L"\u76ee\u6807\u6587\u4ef6";
    if (!values.target.empty() && paths::DirExists(values.target)) {
        targetLabel = L"\u76ee\u6807\u6587\u4ef6\u5939";
    }

    p.fields.push_back({L"\u663e\u793a\u540d\u79f0", values.name, nullptr, 0, true, false});
    p.fields.push_back({targetLabel, values.target, nullptr, link ? 0 : 1, !link, false});
    p.fields.push_back({L"\u5de5\u4f5c\u76ee\u5f55", values.workDir, nullptr, link ? 0 : 2, !link, true});
    p.fields.push_back({L"\u542f\u52a8\u53c2\u6570", values.args, nullptr, 0, !link, true});

    p.checkboxLabel = L"\u4ee5\u7ba1\u7406\u5458\u8eab\u4efd\u8fd0\u884c";
    p.checkboxValue = values.runAsAdmin;
    p.advancedOpen = !values.workDir.empty() || !values.args.empty() || values.runAsAdmin;
    p.iconPath = values.iconPath;
    p.fallbackPath = link ? paths::ItemLinkPath(item.id) : values.target;

    const bool ok = RunPanel(owner, dwrite, theme, scale, p);
    if (!ok || p.fields.size() < 4) return false;
    values.name = p.fields[0].value;
    values.target = p.fields[1].value;
    values.workDir = p.fields[2].value;
    values.args = p.fields[3].value;
    values.iconPath = p.iconPath;  // the pencil menu owns this value now
    values.runAsAdmin = p.checkboxValue;
    return true;
}

void BringEditPanelToFront() {
    if (g_panel.hwnd && ::IsWindow(g_panel.hwnd)) {
        ::SetWindowPos(g_panel.hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        ::SetForegroundWindow(g_panel.hwnd);
    }
}

bool EditLabelPanel(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                    const std::wstring& current, std::wstring& value) {
    return RunLabelPanelImpl(owner, dwrite, theme, scale, current, value);
}

bool EditItemPanel(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                   const Item& item, ItemEditValues& values) {
    return RunItemPanelImpl(owner, dwrite, theme, scale, item, values);
}

bool CreateCategoryPanel(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                         std::wstring& value) {
    return RunCreatePanelImpl(owner, dwrite, theme, scale, value);
}

} // namespace tb::ui
