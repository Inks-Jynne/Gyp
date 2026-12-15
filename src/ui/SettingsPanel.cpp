#include "SettingsPanel.h"

#include <d2d1.h>
#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>
#include <vector>
#include <wrl/client.h>

#include <windowsx.h>

#include "platform/Hotkey.h"
#include "ui/TextFormats.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwmapi.lib")

namespace tb::ui {
namespace {

using Microsoft::WRL::ComPtr;

constexpr float kWidth = 478.0f;
constexpr float kPad = 22.0f;
constexpr float kButtonW = 74.0f;
constexpr float kButtonH = 30.0f;
constexpr float kPanelHeight = 478.0f;

// Explicit vertical rhythm: a section label, then its rows.
// Group 1 (appearance): mode, style, transparency and shortcut icon size.
constexpr float kYAppearance = 52.0f;
constexpr float kYAppearanceRow = 76.0f;
constexpr float kYStyleRow = 112.0f;
constexpr float kYOpacityRow = 152.0f;
constexpr float kYShortcutSizeRow = 188.0f;   // segmented small / standard / large
// Row label column and the shared control origin.
constexpr float kRowLabelX = 22.0f;
constexpr float kRowControlX = 132.0f;   // also fits the 8-character size label
// Group 2 「启动与运行」
constexpr float kYStartup = 234.0f;
constexpr float kYStartupRow1 = 256.0f;
constexpr float kYStartupRow2 = 284.0f;
constexpr float kYStartupRow3 = 312.0f;
// Group 3 「全局热键」
constexpr float kYHotkey = 354.0f;
constexpr float kYHotkeyRow = 376.0f;
constexpr float kYButtons = 426.0f;
// Three equal segments of one radio-style control (one Tab stop).
constexpr float kIconSegmentW = 60.0f;
constexpr float kIconSegmentH = 28.0f;

enum Id {
    kNone = 0,
    kThemeSystem = 1,
    kThemeLight = 2,
    kThemeDark = 3,
    kStyleClassic = 4,
    kStyleGlass = 5,
    kStyleLavender = 6,
    kStyleJelly = 20,
    kShortcutSmall = 21,
    kShortcutStandard = 22,
    kShortcutLarge = 23,
    kShortcutGroup = 24,   // pseudo id used only by the Tab order
    kAutoStart = 7,
    kHideAfterLaunch = 8,
    kHotkeyEnabled = 9,
    kHotkeyField = 10,
    kOpacitySlider = 11,
    kOpacityField = 12,
    kAutoInstallUpdate = 13,
    kCheckUpdate = 102,
    kOk = 100,
    kCancel = 101,
};

struct Slot {
    int id = kNone;
    D2D1_RECT_F rect{};
};

const Slot* FindSlot(const std::vector<Slot>& slots, int id) {
    for (const Slot& slot : slots) {
        if (slot.id == id) return &slot;
    }
    return nullptr;
}

struct Panel {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    const Theme* theme = nullptr;
    float scale = 1.0f;
    SettingsValues values;
    int originalOpacity = 100;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<IDWriteTextFormat> titleFmt;
    ComPtr<IDWriteTextFormat> groupFmt;
    ComPtr<IDWriteTextFormat> bodyFmt;
    ComPtr<IDWriteTextFormat> smallFmt;
    ComPtr<IDWriteTextFormat> buttonFmt;
    std::vector<Slot> slots;
    int hover = kNone;
    int pressed = kNone;
    int focused = kNone;
    bool draggingSlider = false;
    bool capturing = false;
    std::wstring opacityText;
    std::wstring hotkeyCaptureHint;
    bool accepted = false;
    bool done = false;
};

Panel g_panel;
bool g_registered = false;

void EnsureTarget(Panel& p) {
    if (!p.hwnd) return;
    RECT client{};
    ::GetClientRect(p.hwnd, &client);
    const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(std::max<LONG>(1, client.right)),
                                         static_cast<UINT32>(std::max<LONG>(1, client.bottom)));
    if (!p.d2d) ::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, p.d2d.GetAddressOf());
    if (p.target) {
        const D2D1_SIZE_U current = p.target->GetPixelSize();
        if (current.width != size.width || current.height != size.height) {
            if (FAILED(p.target->Resize(&size))) p.target.Reset();
        }
        if (p.target) return;
    }
    if (!p.d2d) return;
    p.d2d->CreateHwndRenderTarget(D2D1::RenderTargetProperties(),
                                  D2D1::HwndRenderTargetProperties(p.hwnd, size),
                                  p.target.GetAddressOf());
}

void BuildSlots(Panel& p) {
    const float s = p.scale;
    p.slots.clear();
    const float rowH = 26.0f;

    const auto add = [&](int id, float x, float y, float cw, float ch) {
        p.slots.push_back({id, D2D1::RectF(x * s, y * s, (x + cw) * s, (y + ch) * s)});
    };

    add(kThemeSystem, kRowControlX, kYAppearanceRow, 96.0f, rowH);
    add(kThemeLight, kRowControlX + 96.0f, kYAppearanceRow, 74.0f, rowH);
    add(kThemeDark, kRowControlX + 170.0f, kYAppearanceRow, 74.0f, rowH);

    add(kStyleClassic, kRowControlX, kYStyleRow, 64.0f, rowH);
    add(kStyleGlass, kRowControlX + 64.0f, kYStyleRow, 84.0f, rowH);
    add(kStyleLavender, kRowControlX + 148.0f, kYStyleRow, 84.0f, rowH);
    add(kStyleJelly, kRowControlX + 232.0f, kYStyleRow, 80.0f, rowH);

    add(kAutoStart, kPad, kYStartupRow1, 180.0f, rowH);
    add(kHideAfterLaunch, kPad, kYStartupRow2, 264.0f, rowH);
    add(kAutoInstallUpdate, kPad, kYStartupRow3, 264.0f, rowH);

    add(kHotkeyEnabled, kPad, kYHotkeyRow, 70.0f, rowH);
    add(kHotkeyField, kPad + 76.0f, kYHotkeyRow - 3.0f, 150.0f, 32.0f);

    add(kOpacitySlider, kRowControlX, kYOpacityRow - 4.0f, 186.0f, 32.0f);
    add(kOpacityField, kRowControlX + 200.0f, kYOpacityRow - 3.0f, 52.0f, 32.0f);

    // Shortcut icon size: small / standard / large, three equal-width segments.
    const float segY = kYShortcutSizeRow - 1.0f;
    add(kShortcutSmall, kRowControlX, segY, kIconSegmentW, kIconSegmentH);
    add(kShortcutStandard, kRowControlX + kIconSegmentW, segY, kIconSegmentW, kIconSegmentH);
    add(kShortcutLarge, kRowControlX + 2.0f * kIconSegmentW, segY, kIconSegmentW, kIconSegmentH);

    add(kCheckUpdate, kPad, kYButtons, 96.0f, kButtonH);
    add(kCancel, kWidth - kPad - kButtonW - 6.0f, kYButtons, kButtonW, kButtonH);
    add(kOk, kWidth - kPad - kButtonW * 2.0f - 16.0f, kYButtons, kButtonW, kButtonH);
}

const Slot* FindSlot(const Panel& p, int id) {
    for (const Slot& slot : p.slots) {
        if (slot.id == id) return &slot;
    }
    return nullptr;
}

const Slot* HitSlot(const Panel& p, POINT pt) {
    for (const Slot& slot : p.slots) {
        if (pt.x >= slot.rect.left && pt.x <= slot.rect.right && pt.y >= slot.rect.top &&
            pt.y <= slot.rect.bottom) {
            return &slot;
        }
    }
    return nullptr;
}

float SliderX(float value, const Slot& slot) {
    const float span = std::max(1.0f, slot.rect.right - slot.rect.left - 20.0f);
    const float t = std::clamp((value - 20.0f) / 80.0f, 0.0f, 1.0f);
    return slot.rect.left + 10.0f + span * t;
}

int SliderValue(float x, const Slot& slot) {
    const float span = std::max(1.0f, slot.rect.right - slot.rect.left - 20.0f);
    const float t = (x - slot.rect.left - 10.0f) / span;
    return std::clamp(static_cast<int>(std::lround(20.0f + t * 80.0f)), 20, 100);
}

void SetOpacityText(Panel& p, int value) {
    wchar_t buffer[8] = {};
    ::swprintf(buffer, 8, L"%d", std::clamp(value, 20, 100));
    p.opacityText = buffer;
}

void PreviewOpacity(Panel& p) {
    if (p.owner) ApplyWindowOpacity(p.owner, std::clamp(p.values.opacity, 20, 100));
}
// ----------------------------------------------------------------- paint ----

void Paint(Panel& p) {
    EnsureTarget(p);
    if (!p.target || !p.theme) return;
    ID2D1HwndRenderTarget* t = p.target.Get();
    t->BeginDraw();
    RECT client{};
    ::GetClientRect(p.hwnd, &client);
    const float width = static_cast<float>(client.right);
    const float height = static_cast<float>(client.bottom);
    const float s = p.scale;
    const Theme& th = *p.theme;
    const SettingsValues& v = p.values;

    ComPtr<ID2D1SolidColorBrush> panelB, borderB, textB, subB, accentB, fieldB, knobB, trackB, hoverB;
    const D2D1_COLOR_F panelColour = th.glass ? th.menuFill : th.menuBackground;
    t->CreateSolidColorBrush(panelColour, panelB.GetAddressOf());
    t->CreateSolidColorBrush(th.menuBorder, borderB.GetAddressOf());
    t->CreateSolidColorBrush(th.text, textB.GetAddressOf());
    t->CreateSolidColorBrush(th.textSecondary, subB.GetAddressOf());
    t->CreateSolidColorBrush(th.accent, accentB.GetAddressOf());
    t->CreateSolidColorBrush(th.inputBackground, fieldB.GetAddressOf());
    t->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.96f), knobB.GetAddressOf());
    t->CreateSolidColorBrush(th.dark ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f)
                                     : D2D1::ColorF(0.16f, 0.16f, 0.22f, 0.12f),
                            trackB.GetAddressOf());
    t->CreateSolidColorBrush(th.hover, hoverB.GetAddressOf());
    if (!panelB || !borderB || !textB || !subB || !accentB || !fieldB || !knobB || !trackB || !hoverB) {
        t->EndDraw();
        return;
    }

    t->Clear(panelColour);
    t->DrawRectangle(D2D1::RectF(0.5f, 0.5f, width - 0.5f, height - 0.5f), borderB.Get(), 1.0f);

    if (p.titleFmt) {
        t->DrawTextW(L"\u8bbe\u7f6e", 2, p.titleFmt.Get(),
                     D2D1::RectF(kPad * s, 14 * s, width, 36 * s), textB.Get());
    }

    const auto groupLabel = [&](float y, const wchar_t* text, UINT32 len) {
        if (p.groupFmt) {
            t->DrawTextW(text, len, p.groupFmt.Get(),
                         D2D1::RectF(kPad * s, (y - 2.0f) * s, width, (y + 16.0f) * s), subB.Get());
        }
    };
    const auto bodyText = [&](const wchar_t* text, UINT32 len, const D2D1_RECT_F& rect,
                              ID2D1Brush* brush) {
        if (p.bodyFmt) t->DrawTextW(text, len, p.bodyFmt.Get(), rect, brush);
    };
    const auto focusRing = [&](const Slot& slot) {
        if (p.focused != slot.id) return;
        const float inset = 2.0f * s;
        const D2D1_RECT_F ring = D2D1::RectF(slot.rect.left + inset, slot.rect.top,
                                            slot.rect.right - inset, slot.rect.bottom);
        t->DrawRoundedRectangle(D2D1::RoundedRect(ring, 6.0f * s, 6.0f * s), accentB.Get(), 1.2f * s);
    };

    const auto radio = [&](const Slot& slot, const wchar_t* text, UINT32 len, bool on) {
        focusRing(slot);
        const float cx = slot.rect.left + 8 * s;
        const float cy = (slot.rect.top + slot.rect.bottom) * 0.5f;
        t->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 7.0f * s, 7.0f * s),
                       on ? accentB.Get() : borderB.Get(), 1.4f * s);
        if (on) {
            t->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 3.2f * s, 3.2f * s), accentB.Get());
        }
        bodyText(text, len,
                 D2D1::RectF(cx + 15 * s, slot.rect.top, slot.rect.right, slot.rect.bottom),
                 textB.Get());
    };
    const auto checkbox = [&](const Slot& slot, const wchar_t* text, UINT32 len, bool on) {
        focusRing(slot);
        const float box = 15.0f * s;
        const float top = (slot.rect.top + slot.rect.bottom) * 0.5f - box * 0.5f;
        const D2D1_RECT_F rect = D2D1::RectF(slot.rect.left + 1 * s, top, slot.rect.left + 1 * s + box,
                                             top + box);
        if (on) {
            t->FillRoundedRectangle(D2D1::RoundedRect(rect, 4.0f * s, 4.0f * s), accentB.Get());
            const float cx = (rect.left + rect.right) * 0.5f;
            const float cy = (rect.top + rect.bottom) * 0.5f;
            t->DrawLine(D2D1::Point2F(cx - 3.4f * s, cy + 0.2f * s),
                        D2D1::Point2F(cx - 1.0f * s, cy + 2.8f * s), panelB.Get(), 1.6f * s);
            t->DrawLine(D2D1::Point2F(cx - 1.0f * s, cy + 2.8f * s),
                        D2D1::Point2F(cx + 3.6f * s, cy - 2.6f * s), panelB.Get(), 1.6f * s);
        } else {
            t->DrawRoundedRectangle(D2D1::RoundedRect(rect, 4.0f * s, 4.0f * s), borderB.Get(),
                                    1.3f * s);
        }
        bodyText(text, len, D2D1::RectF(rect.right + 10 * s, slot.rect.top, slot.rect.right,
                                        slot.rect.bottom),
                 textB.Get());
    };

    groupLabel(kYAppearance, L"\u5916\u89c2", 2);
    if (p.bodyFmt) {
        // One name per row so the three groups of controls are unmistakable.
        const auto rowLabel = [&](float y, const wchar_t* text, UINT32 len) {
            t->DrawTextW(text, len, p.bodyFmt.Get(),
                         D2D1::RectF(kRowLabelX * s, y * s, (kRowControlX - 8.0f) * s,
                                     (y + 24.0f) * s),
                         textB.Get());
        };
        rowLabel(kYAppearanceRow, L"\u989c\u8272\u6a21\u5f0f", 4);      // 颜色模式
        rowLabel(kYStyleRow, L"\u754c\u9762\u98ce\u683c", 4);           // 界面风格
        rowLabel(kYOpacityRow, L"\u7a97\u53e3\u900f\u660e\u5ea6", 5);  // 窗口透明度
        rowLabel(kYShortcutSizeRow, L"\u5feb\u6377\u65b9\u5f0f\u56fe\u6807\u5927\u5c0f", 8);
    }
    const auto slotOf = [&](int id) -> const Slot& {
        static const Slot empty{};
        const Slot* found = FindSlot(p.slots, id);
        return found ? *found : empty;
    };
    radio(slotOf(kThemeSystem), L"\u8ddf\u968f\u7cfb\u7edf", 4, v.themeMode == 0);
    radio(slotOf(kThemeLight), L"\u6d45\u8272", 2, v.themeMode == 1);
    radio(slotOf(kThemeDark), L"\u6df1\u8272", 2, v.themeMode == 2);

    // 界面风格 shares the 「外观」 group: no second title.
    radio(slotOf(kStyleClassic), L"\u7ecf\u5178", 2, v.style == 0);
    radio(slotOf(kStyleGlass), L"\u51b0\u73bb\u7483", 3, v.style == 1);  // 冰玻璃
    radio(slotOf(kStyleLavender), L"\u51b0\u6d45\u7d2b", 3, v.style == 2);
    radio(slotOf(kStyleJelly), L"\u51b0\u679c\u51bb", 3, v.style == 3);  // 冰果冻

    groupLabel(kYStartup, L"\u542f\u52a8\u4e0e\u8fd0\u884c", 5);
    checkbox(slotOf(kAutoStart), L"\u5f00\u673a\u81ea\u542f", 4, v.autoStart);
    checkbox(slotOf(kHideAfterLaunch), L"\u6253\u5f00\u5feb\u6377\u65b9\u5f0f\u540e\u9690\u85cf\u4e3b\u7a97\u53e3", 11,
             v.hideAfterLaunch);

    checkbox(slotOf(kAutoInstallUpdate), L"\u4e0b\u8f7d\u5b8c\u6210\u540e\u81ea\u52a8\u5b89\u88c5\u5e76\u91cd\u542f", 12,
             v.autoInstallUpdate);

    groupLabel(kYHotkey, L"\u5168\u5c40\u70ed\u952e", 4);
    checkbox(slotOf(kHotkeyEnabled), L"\u542f\u7528", 2, v.hotkeyEnabled);

    // hotkey field
    {
        const Slot& slot = *FindSlot(p, kHotkeyField);
        const bool active = p.capturing || p.focused == kHotkeyField;
        const float radius = 7.0f * s;
        t->FillRoundedRectangle(D2D1::RoundedRect(slot.rect, radius, radius), fieldB.Get());
        t->DrawRoundedRectangle(D2D1::RoundedRect(slot.rect, radius, radius),
                                active ? accentB.Get() : borderB.Get(), active ? 1.6f * s : 1.0f);
        const std::wstring& shown = p.capturing ? p.hotkeyCaptureHint : v.hotkey;
        if (p.bodyFmt) {
            t->DrawTextW(shown.c_str(), static_cast<UINT32>(shown.size()), p.bodyFmt.Get(),
                         D2D1::RectF(slot.rect.left + 10 * s, slot.rect.top, slot.rect.right, slot.rect.bottom),
                         p.capturing ? subB.Get() : textB.Get());
        }
        if (p.smallFmt) {
            t->DrawTextW(L"\u70b9\u51fb\u540e\u6309\u4e0b\u7ec4\u5408\u952e", 10, p.smallFmt.Get(),
                         D2D1::RectF(slot.rect.right + 12 * s, slot.rect.top, width, slot.rect.bottom),
                         subB.Get());
        }
    }

    // 窗口透明度 also belongs to 「外观」.
    {
        const Slot& slot = *FindSlot(p, kOpacitySlider);
        const float cy = (slot.rect.top + slot.rect.bottom) * 0.5f;
        const float left = slot.rect.left + 10 * s;
        const float right = slot.rect.right - 10 * s;
        const float thumbX = SliderX(static_cast<float>(v.opacity), slot);
        t->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(left, cy - 2.5f * s, right, cy + 2.5f * s), 2.5f * s, 2.5f * s),
            trackB.Get());
        if (thumbX > left) {
            t->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(left, cy - 2.5f * s, thumbX, cy + 2.5f * s), 2.5f * s,
                                  2.5f * s),
                accentB.Get());
        }
        t->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumbX, cy), 8.0f * s, 8.0f * s), knobB.Get());
        t->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(thumbX, cy), 8.0f * s, 8.0f * s), borderB.Get(),
                       1.0f);
    }
    {
        const Slot& slot = *FindSlot(p, kOpacityField);
        const float radius = 7.0f * s;
        const bool active = p.focused == kOpacityField;
        t->FillRoundedRectangle(D2D1::RoundedRect(slot.rect, radius, radius), fieldB.Get());
        t->DrawRoundedRectangle(D2D1::RoundedRect(slot.rect, radius, radius),
                                active ? accentB.Get() : borderB.Get(), active ? 1.6f * s : 1.0f);
        if (p.bodyFmt && p.buttonFmt) {
            t->DrawTextW(p.opacityText.c_str(), static_cast<UINT32>(p.opacityText.size()),
                         p.buttonFmt.Get(), slot.rect, textB.Get());
        }
        if (p.smallFmt) {
            t->DrawTextW(L"%", 1, p.smallFmt.Get(),
                         D2D1::RectF(slot.rect.right + 6 * s, slot.rect.top,
                                     slot.rect.right + 20 * s, slot.rect.bottom),
                         subB.Get());
        }
    }

    // Shortcut icon size: one rounded track holding three equal segments. The
    // chosen segment gets an accent pill; keyboard focus is a separate outline
    // at the segment bounds with a visible gap around the pill.
    {
        const Slot* segSmall = FindSlot(p, kShortcutSmall);
        const Slot* segStandard = FindSlot(p, kShortcutStandard);
        const Slot* segLarge = FindSlot(p, kShortcutLarge);
        if (segSmall && segStandard && segLarge) {
            const D2D1_RECT_F track = D2D1::RectF(segSmall->rect.left, segSmall->rect.top,
                                                  segLarge->rect.right, segLarge->rect.bottom);
            t->FillRoundedRectangle(D2D1::RoundedRect(track, 8.0f * s, 8.0f * s), fieldB.Get());
            t->DrawRoundedRectangle(D2D1::RoundedRect(track, 8.0f * s, 8.0f * s), borderB.Get(),
                                    1.0f);
            const auto segment = [&](const Slot& slot, const wchar_t* text, UINT32 len,
                                     ShortcutIconSize tier) {
                const bool on = v.shortcutIconSize == tier;
                const bool focused = p.focused == slot.id;
                const bool hot = p.hover == slot.id;
                const float inset = 3.0f * s;
                const D2D1_RECT_F pill = D2D1::RectF(slot.rect.left + inset, slot.rect.top + inset,
                                                     slot.rect.right - inset, slot.rect.bottom - inset);
                if (on) {
                    t->FillRoundedRectangle(D2D1::RoundedRect(pill, 5.5f * s, 5.5f * s), accentB.Get());
                } else if (hot) {
                    t->FillRoundedRectangle(D2D1::RoundedRect(pill, 5.5f * s, 5.5f * s), hoverB.Get());
                }
                if (focused) {
                    const float ringInset = 0.6f * s;
                    const D2D1_RECT_F ring = D2D1::RectF(slot.rect.left + ringInset,
                                                         slot.rect.top + ringInset,
                                                         slot.rect.right - ringInset,
                                                         slot.rect.bottom - ringInset);
                    t->DrawRoundedRectangle(D2D1::RoundedRect(ring, 7.0f * s, 7.0f * s), accentB.Get(),
                                            1.4f * s);
                }
                if (p.buttonFmt) {
                    ID2D1Brush* ink = on ? (th.jelly ? textB.Get() : panelB.Get()) : textB.Get();
                    t->DrawTextW(text, len, p.buttonFmt.Get(), slot.rect, ink);
                }
            };
            segment(*segSmall, L"\u5c0f", 1, ShortcutIconSize::Small);
            segment(*segStandard, L"\u6807\u51c6", 2, ShortcutIconSize::Standard);
            segment(*segLarge, L"\u5927", 1, ShortcutIconSize::Large);
        }
    }

    // buttons
    const auto button = [&](const Slot& slot, const wchar_t* text, UINT32 len, bool primary) {
        focusRing(slot);
        const float radius = 8.0f * s;
        const bool hot = p.hover == slot.id;
        if (primary) {
            if (p.theme && p.theme->jelly) {
                // 冰果冻 primary button: full jelly gradient, brighter upper edge
                // on hover, and a shorter shadow while pressed.
                Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
                const D2D1_GRADIENT_STOP btnStops[2] = {
                    {0.0f, hot ? ColorWithAlpha(p.theme->jellyBtnTop, 1.0f) : p.theme->jellyBtnTop},
                    {1.0f, p.theme->jellyBtnBottom},
                };
                if (SUCCEEDED(t->CreateGradientStopCollection(btnStops, 2, D2D1_GAMMA_2_2,
                                                              D2D1_EXTEND_MODE_CLAMP,
                                                              stops.GetAddressOf())) &&
                    stops) {
                    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> body;
                    if (SUCCEEDED(t->CreateLinearGradientBrush(
                            D2D1::LinearGradientBrushProperties(
                                D2D1::Point2F(0.0f, slot.rect.top),
                                D2D1::Point2F(0.0f, slot.rect.bottom)),
                            stops.Get(), body.GetAddressOf())) &&
                        body) {
                        t->FillRoundedRectangle(D2D1::RoundedRect(slot.rect, radius, radius),
                                                body.Get());
                    }
                }
                Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> sheen;
                if (SUCCEEDED(t->CreateSolidColorBrush(p.theme->glassSheen, sheen.GetAddressOf())) &&
                    sheen) {
                    const float inset = radius * 0.9f;
                    const D2D1_ROUNDED_RECT topRect = D2D1::RoundedRect(
                        D2D1::RectF(slot.rect.left + inset, slot.rect.top + 0.8f * s,
                                    slot.rect.right - inset, slot.rect.top + 2.6f * s),
                        1.5f * s, 1.5f * s);
                    t->FillRoundedRectangle(topRect, sheen.Get());
                }
                Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> rim;
                if (SUCCEEDED(t->CreateSolidColorBrush(p.theme->jellyEdge, rim.GetAddressOf())) &&
                    rim) {
                    t->DrawRoundedRectangle(D2D1::RoundedRect(slot.rect, radius, radius), rim.Get(),
                                            1.0f);
                }
            } else {
                t->FillRoundedRectangle(D2D1::RoundedRect(slot.rect, radius, radius),
                                        hot ? accentB.Get() : accentB.Get());
            }
            if (p.buttonFmt) {
                t->DrawTextW(text, len, p.buttonFmt.Get(), slot.rect,
                             (p.theme && p.theme->jelly) ? textB.Get() : panelB.Get());
            }
        } else {
            t->FillRoundedRectangle(D2D1::RoundedRect(slot.rect, radius, radius), fieldB.Get());
            t->DrawRoundedRectangle(D2D1::RoundedRect(slot.rect, radius, radius),
                                    hot ? accentB.Get() : borderB.Get(), 1.0f);
            if (p.buttonFmt) {
                t->DrawTextW(text, len, p.buttonFmt.Get(), slot.rect, textB.Get());
            }
        }
    };
    button(*FindSlot(p, kCancel), L"\u53d6\u6d88", 2, false);
    button(*FindSlot(p, kOk), L"\u786e\u5b9a", 2, true);

    // 检查更新 sits at the far left of the button row, quieter than the pair.
    if (const Slot* link = FindSlot(p, kCheckUpdate)) {
        const bool hot = p.hover == kCheckUpdate;
        if (hot) {
            t->FillRoundedRectangle(D2D1::RoundedRect(link->rect, 6.0f, 6.0f), accentB.Get());
        }
        if (p.buttonFmt) {
            t->DrawTextW(L"\u68c0\u67e5\u66f4\u65b0", 4, p.buttonFmt.Get(), link->rect,
                         hot ? fieldB.Get() : accentB.Get());
        }
    }

    const HRESULT hr = t->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) p.target.Reset();
}
// ----------------------------------------------------------------- input ----

void CommitOpacity(Panel& p) {
    int value = _wtoi(p.opacityText.c_str());
    if (value <= 0) value = p.values.opacity;
    p.values.opacity = std::clamp(value, 20, 100);
    SetOpacityText(p, p.values.opacity);
    PreviewOpacity(p);
}

void ApplyHotkeyCapture(Panel& p, WPARAM key) {
    if (key == VK_CONTROL || key == VK_SHIFT || key == VK_MENU || key == VK_LWIN || key == VK_RWIN ||
        key == VK_ESCAPE) {
        return;
    }
    HotkeySpec spec;
    spec.modifiers = 0;
    if (::GetKeyState(VK_CONTROL) & 0x8000) spec.modifiers |= MOD_CONTROL;
    if (::GetKeyState(VK_SHIFT) & 0x8000) spec.modifiers |= MOD_SHIFT;
    if (::GetKeyState(VK_MENU) & 0x8000) spec.modifiers |= MOD_ALT;
    if ((::GetKeyState(VK_LWIN) & 0x8000) || (::GetKeyState(VK_RWIN) & 0x8000)) spec.modifiers |= MOD_WIN;
    if (spec.modifiers == 0) return;  // a bare key would hijack normal typing
    spec.virtualKey = static_cast<UINT>(key);
    spec.valid = true;
    p.values.hotkey = DescribeHotkey(spec);
    p.capturing = false;
    ::InvalidateRect(p.hwnd, nullptr, FALSE);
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
    case WM_MOUSEMOVE: {
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (p.draggingSlider) {
            const Slot* slot = FindSlot(p, kOpacitySlider);
            if (slot) {
                p.values.opacity = SliderValue(static_cast<float>(pt.x), *slot);
                SetOpacityText(p, p.values.opacity);
                PreviewOpacity(p);
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        const Slot* hit = HitSlot(p, pt);
        const int id = hit ? hit->id : kNone;
        if (id != p.hover) {
            p.hover = id;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        const Slot* hit = HitSlot(p, pt);
        p.pressed = hit ? hit->id : kNone;
        p.focused = kNone;
        p.capturing = false;
        if (!hit) {
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        switch (hit->id) {
        case kThemeSystem: p.values.themeMode = 0; break;
        case kThemeLight: p.values.themeMode = 1; break;
        case kThemeDark: p.values.themeMode = 2; break;
        case kStyleClassic: p.values.style = 0; break;
        case kStyleGlass: p.values.style = 1; break;
        case kStyleLavender: p.values.style = 2; break;
        case kStyleJelly: p.values.style = 3; break;
        case kShortcutSmall: p.values.shortcutIconSize = ShortcutIconSize::Small; break;
        case kShortcutStandard: p.values.shortcutIconSize = ShortcutIconSize::Standard; break;
        case kShortcutLarge: p.values.shortcutIconSize = ShortcutIconSize::Large; break;
        case kAutoStart: p.values.autoStart = !p.values.autoStart; break;
        case kHideAfterLaunch: p.values.hideAfterLaunch = !p.values.hideAfterLaunch; break;
        case kAutoInstallUpdate: p.values.autoInstallUpdate = !p.values.autoInstallUpdate; break;
        case kHotkeyEnabled: p.values.hotkeyEnabled = !p.values.hotkeyEnabled; break;
        case kHotkeyField:
            p.focused = kHotkeyField;
            p.capturing = true;
            break;
        case kOpacitySlider:
            p.draggingSlider = true;
            p.values.opacity = SliderValue(static_cast<float>(pt.x), *hit);
            SetOpacityText(p, p.values.opacity);
            PreviewOpacity(p);
            ::SetCapture(hwnd);
            break;
        case kOpacityField:
            p.focused = kOpacityField;
            break;
        default:
            break;
        }
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONUP: {
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (p.draggingSlider) {
            p.draggingSlider = false;
            if (::GetCapture() == hwnd) ::ReleaseCapture();
            CommitOpacity(p);
            return 0;
        }
        const Slot* hit = HitSlot(p, pt);
        const int id = hit ? hit->id : kNone;
        const int pressed = p.pressed;
        p.pressed = kNone;
        if (id != kNone && id == pressed) {
            if (id == kOk) {
                CommitOpacity(p);
                p.accepted = true;
                p.done = true;
            } else if (id == kCheckUpdate) {
                // Keep what the user already changed, then hand over to the panel.
                CommitOpacity(p);
                p.values.openUpdate = true;
                p.accepted = true;
                p.done = true;
            } else if (id == kCancel) {
                p.done = true;
            }
        }
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_KEYDOWN: {
        if (p.capturing) {
            if (wParam == VK_ESCAPE) {
                p.capturing = false;
                ::InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            ApplyHotkeyCapture(p, wParam);
            return 0;
        }
        if (p.focused == kOpacityField) {
            if (wParam >= L'0' && wParam <= L'9') {
                if (p.opacityText.size() < 3) p.opacityText.push_back(static_cast<wchar_t>(wParam));
                p.values.opacity = std::clamp(_wtoi(p.opacityText.c_str()), 20, 100);
                PreviewOpacity(p);
                ::InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_BACK) {
                if (!p.opacityText.empty()) p.opacityText.pop_back();
                if (p.opacityText.empty()) p.opacityText = L"";
                p.values.opacity = p.opacityText.empty() ? 20 : std::clamp(_wtoi(p.opacityText.c_str()), 20, 100);
                PreviewOpacity(p);
                ::InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (wParam == VK_RETURN && (p.focused == kOpacityField || p.focused == kNone)) {
            CommitOpacity(p);
            p.accepted = true;
            p.done = true;
            return 0;
        }
        // Arrow keys move between the three icon-size segments. Focus and
        // selection travel together; Space (or Enter) on the focused segment
        // confirms that option.
        if (wParam == VK_LEFT || wParam == VK_RIGHT) {
            int tier = -1;
            if (p.focused == kShortcutSmall) tier = 0;
            else if (p.focused == kShortcutStandard) tier = 1;
            else if (p.focused == kShortcutLarge) tier = 2;
            if (tier >= 0) {
                const int step = (wParam == VK_LEFT) ? -1 : 1;
                tier = std::clamp(tier + step, 0, 2);
                p.values.shortcutIconSize = static_cast<ShortcutIconSize>(tier);
                p.focused = kShortcutSmall + tier;
                ::InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (wParam == VK_ESCAPE) {
            p.done = true;
            return 0;
        }
        if (wParam == VK_TAB) {
            // Walk the panel top to bottom; Shift+Tab walks back. The three
            // icon-size segments are one stop: entering the group focuses the
            // selected segment, leaving it moves to the next control.
            static const int order[] = {kThemeSystem,  kThemeLight,   kThemeDark,
                                        kStyleClassic, kStyleGlass,   kStyleLavender,
                                        kStyleJelly,
                                        kAutoStart,    kHideAfterLaunch, kAutoInstallUpdate, kHotkeyEnabled,
                                        kHotkeyField,  kOpacitySlider, kOpacityField,
                                        kShortcutGroup,
                                        kCheckUpdate,  kOk,           kCancel};
            int current = -1;
            int focused = p.focused;
            if (focused == kShortcutSmall || focused == kShortcutStandard ||
                focused == kShortcutLarge) {
                focused = kShortcutGroup;
            }
            for (int i = 0; i < static_cast<int>(std::size(order)); ++i) {
                if (order[i] == focused) current = i;
            }
            const int step = (::GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1;
            const int count = static_cast<int>(std::size(order));
            const int next = (current + step + count) % count;
            int nextId = order[next];
            if (nextId == kShortcutGroup) {
                const int tier = std::clamp(static_cast<int>(p.values.shortcutIconSize), 0, 2);
                nextId = kShortcutSmall + tier;
            }
            p.focused = nextId;
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == VK_SPACE || wParam == VK_RETURN) {
            switch (p.focused) {
            case kThemeSystem: p.values.themeMode = 0; break;
            case kThemeLight: p.values.themeMode = 1; break;
            case kThemeDark: p.values.themeMode = 2; break;
            case kStyleClassic: p.values.style = 0; break;
            case kStyleGlass: p.values.style = 1; break;
            case kStyleLavender: p.values.style = 2; break;
            case kStyleJelly: p.values.style = 3; break;
            case kShortcutSmall: p.values.shortcutIconSize = ShortcutIconSize::Small; break;
            case kShortcutStandard: p.values.shortcutIconSize = ShortcutIconSize::Standard; break;
            case kShortcutLarge: p.values.shortcutIconSize = ShortcutIconSize::Large; break;
            case kAutoStart: p.values.autoStart = !p.values.autoStart; break;
            case kHideAfterLaunch: p.values.hideAfterLaunch = !p.values.hideAfterLaunch; break;
            case kAutoInstallUpdate: p.values.autoInstallUpdate = !p.values.autoInstallUpdate; break;
            case kHotkeyEnabled: p.values.hotkeyEnabled = !p.values.hotkeyEnabled; break;
            case kHotkeyField:
                p.capturing = true;
                break;
            case kOk:
                CommitOpacity(p);
                p.accepted = true;
                p.done = true;
                return 0;
            case kCheckUpdate:
                CommitOpacity(p);
                p.values.openUpdate = true;
                p.accepted = true;
                p.done = true;
                return 0;
            case kCancel:
                p.done = true;
                return 0;
            default:
                break;
            }
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        break;
    }
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && !p.done) {
            p.done = true;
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
                             DWRITE_FONT_STRETCH_NORMAL, 15.0f * s, L"zh-cn",
                             p.titleFmt.GetAddressOf());
    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, 11.0f * s, L"zh-cn",
                             p.groupFmt.GetAddressOf());
    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, 12.5f * s, L"zh-cn",
                             p.bodyFmt.GetAddressOf());
    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, 11.0f * s, L"zh-cn",
                             p.smallFmt.GetAddressOf());
    dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, 12.0f * s, L"zh-cn",
                             p.buttonFmt.GetAddressOf());

    for (IDWriteTextFormat* format : {p.titleFmt.Get(), p.groupFmt.Get(), p.bodyFmt.Get(),
                                      p.smallFmt.Get()}) {
        if (format) {
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }
    if (p.buttonFmt) {
        p.buttonFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        p.buttonFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        p.buttonFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
}

} // namespace

bool ShowSettingsPanel(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                       SettingsValues& values) {
    if (!dwrite) return false;

    if (!g_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &PanelProc;
        wc.hInstance = ::GetModuleHandleW(nullptr);
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"Gyp.SettingsPanel";
        ::RegisterClassExW(&wc);
        g_registered = true;
    }

    Panel& p = g_panel;
    p = Panel();
    p.owner = owner;
    p.theme = &theme;
    p.scale = scale > 0.0f ? scale : 1.0f;
    p.values = values;
    p.originalOpacity = values.opacity;
    p.hotkeyCaptureHint = L"\u6309\u4e0b\u7ec4\u5408\u952e";
    SetOpacityText(p, p.values.opacity);

    ConfigureFormats(p, dwrite);

    const int width = static_cast<int>(std::lround(kWidth * p.scale));
    const int height = static_cast<int>(std::lround(kPanelHeight * p.scale));

    RECT ownerRect{};
    if (!owner || !::GetWindowRect(owner, &ownerRect)) return false;
    int x = ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2;
    int y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - height) / 2;
    // Keep the whole panel inside the work area of the owner's monitor. The extra
    // row makes the panel taller, and at 125-200% DPI centring on a small window
    // can otherwise push the bottom buttons off screen.
    if (HMONITOR monitor = ::MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST)) {
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (::GetMonitorInfoW(monitor, &info)) {
            const RECT& work = info.rcWork;
            x = std::min(x, static_cast<int>(work.right) - width);
            y = std::min(y, static_cast<int>(work.bottom) - height);
            x = std::max(x, static_cast<int>(work.left));
            y = std::max(y, static_cast<int>(work.top));
        }
    }

    HWND hwnd = ::CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"Gyp.SettingsPanel", L"",
                                  WS_POPUP, x, y, width, height, owner, nullptr,
                                  ::GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return false;
    p.hwnd = hwnd;
    BuildSlots(p);

    BOOL dark = theme.dark ? TRUE : FALSE;
    ::DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    DWORD corner = 2;
    ::DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));

    ::ShowWindow(hwnd, SW_SHOWNA);
    ::SetForegroundWindow(hwnd);
    ::SetFocus(hwnd);

    MSG msg{};
    while (!p.done && ::GetMessageW(&msg, nullptr, 0, 0)) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
    ::DestroyWindow(hwnd);
    p.target.Reset();
    if (owner) ::SetForegroundWindow(owner);

    if (!p.accepted) ApplyWindowOpacity(owner, p.originalOpacity);
    if (p.accepted) values = p.values;
    return p.accepted;
}

} // namespace tb::ui
