#include "EditDialogs.h"

#include "app/Resource.h"
#include "core/AppPaths.h"
#include "platform/Hotkey.h"
#include "core/Utf.h"
#include "ui/Dialogs.h"
#include "ui/TextFormats.h"

#include <commctrl.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cwchar>

using Microsoft::WRL::ComPtr;

namespace tb::ui {
namespace {

std::wstring Trim(const std::wstring& text) {
    const size_t first = text.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return std::wstring();
    const size_t last = text.find_last_not_of(L" \t\r\n");
    return text.substr(first, last - first + 1);
}

HFONT MakeDialogFont(HWND window) {
    HDC dc = ::GetDC(window);
    const int dpi = dc ? ::GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc) ::ReleaseDC(window, dc);

    const std::wstring face = UiFontFaceForGdi();

    LOGFONTW lf{};
    lf.lfHeight = -::MulDiv(10, dpi, 72);  // ~13 px at 96 dpi, same as the sidebar
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfOutPrecision = OUT_TT_PRECIS;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    ::lstrcpynW(lf.lfFaceName, face.c_str(), LF_FACESIZE);
    HFONT font = ::CreateFontIndirectW(&lf);
    if (!font) {
        ::lstrcpynW(lf.lfFaceName, L"Microsoft YaHei UI", LF_FACESIZE);
        font = ::CreateFontIndirectW(&lf);
    }
    return font;
}

BOOL CALLBACK ApplyFontProc(HWND child, LPARAM font) {
    ::SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(font), TRUE);
    return TRUE;
}

void ApplyUiFont(HWND dialog, HFONT font) {
    if (!font) return;
    ::SendMessageW(dialog, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    ::EnumChildWindows(dialog, &ApplyFontProc, reinterpret_cast<LPARAM>(font));
}

std::wstring ReadEdit(HWND dialog, int id) {
    HWND edit = ::GetDlgItem(dialog, id);
    if (!edit) return std::wstring();
    const int n = ::GetWindowTextLengthW(edit);
    std::wstring text(static_cast<size_t>(n) + 1, L'\0');
    const int copied = ::GetWindowTextW(edit, text.data(), n + 1);
    text.resize(copied > 0 ? static_cast<size_t>(copied) : 0);
    return text;
}

} // namespace

// Standard file/folder pickers (kept file-local, then re-exported below).
static std::wstring PickPathImpl(HWND owner, bool folders, const wchar_t* title,
                                 const wchar_t* filter) {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog))) ||
        !dialog) {
        return std::wstring();
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    options |= FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST;
    if (folders) options |= FOS_PICKFOLDERS;
    dialog->SetOptions(options);
    if (title) dialog->SetTitle(title);

    if (filter) {
        const COMDLG_FILTERSPEC specs[] = {{L"支持的格式", filter}, {L"所有文件", L"*.*"}};
        dialog->SetFileTypes(2, specs);
    }

    if (FAILED(dialog->Show(owner))) return std::wstring();
    ComPtr<IShellItem> item;
    if (FAILED(dialog->GetResult(&item)) || !item) return std::wstring();
    PWSTR path = nullptr;
    std::wstring result;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
        result = path;
        ::CoTaskMemFree(path);
    }
    return result;
}

namespace {

HICON LoadPreviewIcon(const Item& item, const std::wstring& iconPath) {
    std::wstring path = iconPath;
    if (path.empty()) path = item.IsLink() ? paths::ItemLinkPath(item.id) : item.target;
    if (path.empty()) return nullptr;

    SHFILEINFOW info{};
    if (::SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON) &&
        info.hIcon) {
        return info.hIcon;
    }
    return static_cast<HICON>(::LoadImageW(nullptr, path.c_str(), IMAGE_ICON, 32, 32,
                                           LR_LOADFROMFILE | LR_DEFAULTSIZE));
}

// ---------------------------------------------------------------------------
// 编辑标签
// ---------------------------------------------------------------------------

struct LabelContext {
    std::wstring current;
    std::wstring value;
    HFONT font = nullptr;
};

LabelContext* g_labelContext = nullptr;

INT_PTR CALLBACK LabelProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    LabelContext* context = g_labelContext;

    switch (message) {
    case WM_INITDIALOG: {
        context = reinterpret_cast<LabelContext*>(lParam);
        g_labelContext = context;
        context->font = MakeDialogFont(dialog);
        ApplyUiFont(dialog, context->font);
        ::SetDlgItemTextW(dialog, IDC_LABEL_NAME, context->current.c_str());
        ::SendDlgItemMessageW(dialog, IDC_LABEL_NAME, EM_SETLIMITTEXT, kMaxCategoryNameLen, 0);
        ::SendDlgItemMessageW(dialog, IDC_LABEL_NAME, EM_SETSEL, 0, -1);
        ::SetFocus(::GetDlgItem(dialog, IDC_LABEL_NAME));
        return FALSE;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDOK: {
            if (!context) return TRUE;
            context->value = Trim(ReadEdit(dialog, IDC_LABEL_NAME));
            if (context->value.empty()) {
                dlg::Info(dialog, L"Gyp", L"\u540d\u79f0\u4e0d\u80fd\u4e3a\u7a7a\u3002");
                ::SetFocus(::GetDlgItem(dialog, IDC_LABEL_NAME));
                return TRUE;
            }
            ::EndDialog(dialog, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            ::EndDialog(dialog, IDCANCEL);
            return TRUE;
        default:
            break;
        }
        return FALSE;
    case WM_CLOSE:
        ::EndDialog(dialog, IDCANCEL);
        return TRUE;
    case WM_DESTROY:
        if (context && context->font) {
            ::DeleteObject(context->font);
            context->font = nullptr;
        }
        return FALSE;
    default:
        break;
    }
    return FALSE;
}

// ---------------------------------------------------------------------------
// 编辑快捷方式
// ---------------------------------------------------------------------------

struct ItemContext {
    Item item;
    ItemEditValues values;
    bool isLink = false;
    HICON preview = nullptr;
    HFONT font = nullptr;
};

void RefreshPreview(HWND dialog, ItemContext& context) {
    if (context.preview) {
        ::DestroyIcon(context.preview);
        context.preview = nullptr;
    }
    context.preview = LoadPreviewIcon(context.item, context.values.iconPath);
    ::SendDlgItemMessageW(dialog, IDC_ITEM_ICON, STM_SETICON,
                          reinterpret_cast<WPARAM>(context.preview), 0);
}

void EnableItemField(HWND dialog, int id, bool enabled) {
    if (HWND control = ::GetDlgItem(dialog, id)) ::EnableWindow(control, enabled ? TRUE : FALSE);
}

ItemContext* g_itemContext = nullptr;

INT_PTR CALLBACK ItemProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    ItemContext* context = g_itemContext;

    switch (message) {
    case WM_INITDIALOG: {
        context = reinterpret_cast<ItemContext*>(lParam);
        g_itemContext = context;
        context->font = MakeDialogFont(dialog);
        ApplyUiFont(dialog, context->font);

        const Item& item = context->item;
        ::SetDlgItemTextW(dialog, IDC_ITEM_NAME, item.name.c_str());
        ::SendDlgItemMessageW(dialog, IDC_ITEM_NAME, EM_SETLIMITTEXT, kMaxItemNameLen, 0);
        ::SetDlgItemTextW(dialog, IDC_ITEM_TARGET, item.target.c_str());
        ::SetDlgItemTextW(dialog, IDC_ITEM_WORKDIR, item.workDir.c_str());
        ::SetDlgItemTextW(dialog, IDC_ITEM_ARGS, item.args.c_str());
        ::CheckDlgButton(dialog, IDC_ITEM_ADMIN, item.runAsAdmin ? BST_CHECKED : BST_UNCHECKED);

        if (context->isLink) {
            // A .lnk carries its own target, arguments and working directory.
            EnableItemField(dialog, IDC_ITEM_TARGET, false);
            EnableItemField(dialog, IDC_ITEM_WORKDIR, false);
            EnableItemField(dialog, IDC_ITEM_ARGS, false);
            EnableItemField(dialog, IDC_ITEM_BROWSE_FILE, false);
            EnableItemField(dialog, IDC_ITEM_BROWSE_DIR, false);
            ::SetDlgItemTextW(dialog, IDC_ITEM_HINT,
                              L"\u8be5\u6761\u76ee\u6765\u81ea\u5feb\u6377\u65b9\u5f0f\uff1a"
                              L"\u76ee\u6807\u3001\u5de5\u4f5c\u76ee\u5f55\u4e0e\u53c2\u6570\u7531 .lnk \u672c\u8eab\u51b3\u5b9a\uff0c"
                              L"\u6b64\u5904\u53ef\u6539\u540d\u79f0\u3001\u56fe\u6807\u548c\u6743\u9650\u3002");
        }

        RefreshPreview(dialog, *context);
        ::SetFocus(::GetDlgItem(dialog, IDC_ITEM_NAME));
        ::SendDlgItemMessageW(dialog, IDC_ITEM_NAME, EM_SETSEL, 0, -1);
        return FALSE;
    }
    case WM_COMMAND:
        if (!context) return FALSE;
        switch (LOWORD(wParam)) {
        case IDOK: {
            context->values.name = Trim(ReadEdit(dialog, IDC_ITEM_NAME));
            if (context->values.name.empty()) {
                dlg::Info(dialog, L"Gyp", L"\u540d\u79f0\u4e0d\u80fd\u4e3a\u7a7a\u3002");
                ::SetFocus(::GetDlgItem(dialog, IDC_ITEM_NAME));
                return TRUE;
            }
            if (!context->isLink) {
                context->values.target = Trim(ReadEdit(dialog, IDC_ITEM_TARGET));
                context->values.workDir = Trim(ReadEdit(dialog, IDC_ITEM_WORKDIR));
                context->values.args = Trim(ReadEdit(dialog, IDC_ITEM_ARGS));
            } else {
                context->values.target = context->item.target;
                context->values.workDir = context->item.workDir;
                context->values.args = context->item.args;
            }
            context->values.runAsAdmin =
                ::IsDlgButtonChecked(dialog, IDC_ITEM_ADMIN) == BST_CHECKED;
            ::EndDialog(dialog, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            ::EndDialog(dialog, IDCANCEL);
            return TRUE;
        case IDC_ITEM_ICON_PICK: {
            const std::wstring picked = PickPathImpl(
                dialog, false, L"\u9009\u62e9\u56fe\u6807",
                L"*.ico;*.exe;*.dll;*.png;*.jpg;*.bmp");
            if (!picked.empty()) {
                context->values.iconPath = picked;
                RefreshPreview(dialog, *context);
            }
            return TRUE;
        }
        case IDC_ITEM_ICON_RESET:
            context->values.iconPath.clear();
            RefreshPreview(dialog, *context);
            return TRUE;
        case IDC_ITEM_BROWSE_FILE: {
            const std::wstring picked =
                PickPathImpl(dialog, false, L"\u9009\u62e9\u76ee\u6807", L"*.*");
            if (!picked.empty()) ::SetDlgItemTextW(dialog, IDC_ITEM_TARGET, picked.c_str());
            return TRUE;
        }
        case IDC_ITEM_BROWSE_DIR: {
            const std::wstring picked =
                PickPathImpl(dialog, true, L"\u9009\u62e9\u5de5\u4f5c\u76ee\u5f55", nullptr);
            if (!picked.empty()) ::SetDlgItemTextW(dialog, IDC_ITEM_WORKDIR, picked.c_str());
            return TRUE;
        }
        default:
            break;
        }
        return FALSE;
    case WM_CLOSE:
        ::EndDialog(dialog, IDCANCEL);
        return TRUE;
    case WM_DESTROY:
        if (context) {
            if (context->preview) {
                ::DestroyIcon(context->preview);
                context->preview = nullptr;
            }
            if (context->font) {
                ::DeleteObject(context->font);
                context->font = nullptr;
            }
        }
        return FALSE;
    default:
        break;
    }
    return FALSE;
}

} // namespace

bool EditLabelDialog(HWND owner, const std::wstring& current, std::wstring& value) {
    LabelContext context;
    context.current = current;
    const INT_PTR result = ::DialogBoxParamW(::GetModuleHandleW(nullptr),
                                             MAKEINTRESOURCEW(IDD_EDIT_LABEL), owner,
                                             &LabelProc, reinterpret_cast<LPARAM>(&context));
    if (result != IDOK) return false;
    value = context.value;
    return true;
}

bool EditShortcutDialog(HWND owner, const Item& item, ItemEditValues& values) {
    ItemContext context;
    context.item = item;
    context.isLink = item.IsLink();
    context.values.name = item.name;
    context.values.target = item.target;
    context.values.workDir = item.workDir;
    context.values.args = item.args;
    context.values.iconPath = item.iconPath;
    context.values.runAsAdmin = item.runAsAdmin;

    const INT_PTR result = ::DialogBoxParamW(::GetModuleHandleW(nullptr),
                                             MAKEINTRESOURCEW(IDD_EDIT_ITEM), owner,
                                             &ItemProc, reinterpret_cast<LPARAM>(&context));
    if (result != IDOK) return false;
    values = context.values;
    return true;
}


// ---------------------------------------------------------------------------
// 设置
// ---------------------------------------------------------------------------

struct SettingsContext {
    SettingsValues values;
    HFONT font = nullptr;
    int originalOpacity = 100;
};

constexpr int kMinOpacity = 20;
constexpr int kMaxOpacity = 100;

void SyncOpacityControls(HWND dialog, int percent);

// ---------------------------------------------------------------------------
// Opacity slider: a drawn track with a round handle that swells while the user
// drags it and springs back on release (macOS-style volume control).
// ---------------------------------------------------------------------------

constexpr int kSliderMin = 20;
constexpr int kSliderMax = 100;
constexpr int kSliderTrackHeight = 5;
constexpr int kSliderInset = 12;     // room for the handle at either end
constexpr float kSliderRadiusIdle = 6.0f;
constexpr float kSliderRadiusDrag = 8.0f;

struct SliderState {
    HWND hwnd = nullptr;
    ULONGLONG lastTick = 0;
    HWND dialog = nullptr;
    int value = 100;
    float radius = kSliderRadiusIdle;
    float velocity = 0.0f;
    float targetRadius = kSliderRadiusIdle;
    bool dragging = false;
    UINT_PTR timer = 0;
};

SliderState g_slider;

void SliderStopTimer() {
    if (g_slider.timer && g_slider.hwnd) ::KillTimer(g_slider.hwnd, g_slider.timer);
    if (g_slider.timer) ::timeEndPeriod(1);
    g_slider.timer = 0;
}

void SliderEnsureTimer() {
    if (!g_slider.hwnd || g_slider.timer) return;
    g_slider.lastTick = ::GetTickCount64();
    ::timeBeginPeriod(1);  // otherwise the 16 ms timer fires at 16..31 ms
    g_slider.timer = ::SetTimer(g_slider.hwnd, 1, 15, nullptr);
}

float SliderXForValue(int value, int width) {
    const float span = static_cast<float>(std::max(1, width - 2 * kSliderInset));
    const float t = static_cast<float>(value - kSliderMin) / static_cast<float>(kSliderMax - kSliderMin);
    return kSliderInset + span * std::clamp(t, 0.0f, 1.0f);
}

int SliderValueForX(int x, int width) {
    const float span = static_cast<float>(std::max(1, width - 2 * kSliderInset));
    const float t = (static_cast<float>(x) - kSliderInset) / span;
    return std::clamp(kSliderMin + static_cast<int>(std::lround(t * (kSliderMax - kSliderMin))),
                      kSliderMin, kSliderMax);
}

void SliderNotify(HWND dialog, int value) {
    wchar_t text[16] = {};
    ::swprintf(text, 16, L"%d", value);
    ::SetDlgItemTextW(dialog, IDC_SET_OPACITY_VALUE, text);
}

// Draws an anti-aliased disc by blending a small premultiplied ARGB patch; GDI's
// Ellipse has no smoothing and the knob is too small for its staircase to hide.
void BlendDisc(HDC dc, int centreX, int centreY, float radius, float alpha, COLORREF colour) {
    if (radius < 0.5f || alpha <= 0.003f) return;
    const int size = static_cast<int>(std::ceil(radius * 2.0f)) + 4;
    const int originX = centreX - size / 2;
    const int originY = centreY - size / 2;

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;  // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP bitmap = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap || !bits) {
        if (bitmap) ::DeleteObject(bitmap);
        return;
    }

    const float centre = static_cast<float>(size) * 0.5f;
    const float red = static_cast<float>(GetRValue(colour));
    const float green = static_cast<float>(GetGValue(colour));
    const float blue = static_cast<float>(GetBValue(colour));
    auto* pixels = static_cast<unsigned char*>(bits);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - centre;
            const float dy = static_cast<float>(y) + 0.5f - centre;
            const float distance = std::sqrt(dx * dx + dy * dy);
            // One pixel of coverage feathering is enough at this size.
            const float coverage = std::clamp(radius - distance + 0.5f, 0.0f, 1.0f);
            const float a = coverage * alpha;
            const size_t offset = (static_cast<size_t>(y) * size + x) * 4;
            pixels[offset + 0] = static_cast<unsigned char>(blue * a);
            pixels[offset + 1] = static_cast<unsigned char>(green * a);
            pixels[offset + 2] = static_cast<unsigned char>(red * a);
            pixels[offset + 3] = static_cast<unsigned char>(a * 255.0f);
        }
    }

    HDC memory = ::CreateCompatibleDC(dc);
    HGDIOBJ old = ::SelectObject(memory, bitmap);
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    ::AlphaBlend(dc, originX, originY, size, size, memory, 0, 0, size, size, blend);
    ::SelectObject(memory, old);
    ::DeleteDC(memory);
    ::DeleteObject(bitmap);
}

void SliderPaint(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC windowDc = ::BeginPaint(hwnd, &ps);
    if (!windowDc) return;

    RECT client{};
    ::GetClientRect(hwnd, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;

    // Double buffer: repainting straight to the window flickered on every frame.
    HDC dc = ::CreateCompatibleDC(windowDc);
    HBITMAP buffer = ::CreateCompatibleBitmap(windowDc, std::max(1, width), std::max(1, height));
    HGDIOBJ oldBuffer = dc ? ::SelectObject(dc, buffer) : nullptr;

    const float cy = static_cast<float>(height) * 0.5f;
    const float thumbX = SliderXForValue(g_slider.value, width);

    ::FillRect(dc, &client, ::GetSysColorBrush(COLOR_BTNFACE));

    const auto roundedBar = [&](float from, float to, COLORREF colour) {
        const int top = static_cast<int>(std::lround(cy - kSliderTrackHeight * 0.5f));
        HBRUSH brush = ::CreateSolidBrush(colour);
        HPEN pen = ::CreatePen(PS_SOLID, 1, colour);
        HGDIOBJ oldBrush = ::SelectObject(dc, brush);
        HGDIOBJ oldPen = ::SelectObject(dc, pen);
        ::RoundRect(dc, static_cast<int>(std::lround(from)), top, static_cast<int>(std::lround(to)),
                    top + kSliderTrackHeight, kSliderTrackHeight, kSliderTrackHeight);
        ::SelectObject(dc, oldPen);
        ::SelectObject(dc, oldBrush);
        ::DeleteObject(pen);
        ::DeleteObject(brush);
    };

    roundedBar(static_cast<float>(kSliderInset), static_cast<float>(width - kSliderInset),
               RGB(0xE2, 0xE6, 0xEE));
    if (thumbX > static_cast<float>(kSliderInset)) {
        roundedBar(static_cast<float>(kSliderInset), thumbX, RGB(0x4C, 0x7D, 0xF3));
    }

    const int centreX = static_cast<int>(std::lround(thumbX));
    const int centreY = static_cast<int>(std::lround(cy));
    // A soft shadow instead of an outline: gives depth without a hard border.
    BlendDisc(dc, centreX, centreY + 1, g_slider.radius + 1.2f, 0.16f, RGB(0x2A, 0x38, 0x55));
    BlendDisc(dc, centreX, centreY, g_slider.radius, 1.0f, RGB(0xFF, 0xFF, 0xFF));

    if (dc) {
        ::BitBlt(windowDc, 0, 0, width, height, dc, 0, 0, SRCCOPY);
        ::SelectObject(dc, oldBuffer);
        ::DeleteObject(buffer);
        ::DeleteDC(dc);
    }

    ::EndPaint(hwnd, &ps);
}

void SliderSetValue(int value) {
    const int clamped = std::clamp(value, kSliderMin, kSliderMax);
    if (clamped == g_slider.value) return;
    g_slider.value = clamped;
    if (g_slider.hwnd) ::InvalidateRect(g_slider.hwnd, nullptr, FALSE);
}

LRESULT CALLBACK OpacitySliderProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam,
                                   UINT_PTR, DWORD_PTR) {
    switch (message) {
    case WM_PAINT:
        SliderPaint(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_LBUTTONDOWN: {
        RECT client{};
        ::GetClientRect(hwnd, &client);
        g_slider.dragging = true;
        g_slider.targetRadius = kSliderRadiusDrag;
        SliderEnsureTimer();
        ::SetCapture(hwnd);
        SliderSetValue(SliderValueForX(GET_X_LPARAM(lParam), client.right - client.left));
        SliderNotify(g_slider.dialog, g_slider.value);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (g_slider.dragging) {
            RECT client{};
            ::GetClientRect(hwnd, &client);
            SliderSetValue(SliderValueForX(GET_X_LPARAM(lParam), client.right - client.left));
            SliderNotify(g_slider.dialog, g_slider.value);
        }
        return 0;
    case WM_LBUTTONUP:
        if (g_slider.dragging) {
            g_slider.dragging = false;
            g_slider.targetRadius = kSliderRadiusIdle;
            SliderEnsureTimer();
            if (::GetCapture() == hwnd) ::ReleaseCapture();
        }
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_LEFT || wParam == VK_RIGHT) {
            SliderSetValue(g_slider.value + (wParam == VK_RIGHT ? 1 : -1));
            SliderNotify(g_slider.dialog, g_slider.value);
            return 0;
        }
        break;
    case WM_TIMER: {
        // Spring toward the target using the real frame delta, so the motion stays
        // smooth even when the timer fires a little late.
        const ULONGLONG now = ::GetTickCount64();
        float dt = static_cast<float>(now - g_slider.lastTick) / 1000.0f;
        g_slider.lastTick = now;
        dt = std::clamp(dt, 0.001f, 0.033f);

        constexpr float stiffness = 420.0f;
        constexpr float damping = 30.0f;
        const float diff = g_slider.targetRadius - g_slider.radius;
        g_slider.velocity += (diff * stiffness - g_slider.velocity * damping) * dt;
        g_slider.radius += g_slider.velocity * dt;
        if (std::fabs(g_slider.targetRadius - g_slider.radius) < 0.03f &&
            std::fabs(g_slider.velocity) < 0.7f) {
            g_slider.radius = g_slider.targetRadius;
            g_slider.velocity = 0.0f;
            SliderStopTimer();
        }
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_DESTROY:
        SliderStopTimer();
        g_slider = SliderState();
        return 0;
    default:
        break;
    }
    return ::DefSubclassProc(hwnd, message, wParam, lParam);
}

int ReadOpacityEdit(HWND dialog) {
    wchar_t text[16] = {};
    ::GetDlgItemTextW(dialog, IDC_SET_OPACITY_VALUE, text, 16);
    int value = _wtoi(text);
    if (value <= 0) value = kMaxOpacity;
    return std::clamp(value, kMinOpacity, kMaxOpacity);
}

void SyncOpacityControls(HWND dialog, int percent) {
    const int clamped = std::clamp(percent, kMinOpacity, kMaxOpacity);
    g_slider.dialog = dialog;
    SliderSetValue(clamped);
    wchar_t text[16] = {};
    ::swprintf(text, 16, L"%d", clamped);
    ::SetDlgItemTextW(dialog, IDC_SET_OPACITY_VALUE, text);
}

SettingsContext* g_settingsContext = nullptr;

// Turns a key press into "Ctrl+Alt+K" and stores it in the dialog context.
LRESULT CALLBACK HotkeyFieldProc(HWND field, UINT message, WPARAM wParam, LPARAM lParam,
                                 UINT_PTR, DWORD_PTR refData) {
    if (message == WM_KEYDOWN || message == WM_SYSKEYDOWN) {
        const UINT key = static_cast<UINT>(wParam);
        if (key != VK_CONTROL && key != VK_SHIFT && key != VK_MENU && key != VK_LWIN &&
            key != VK_RWIN && key != VK_TAB && key != VK_ESCAPE && key != VK_RETURN) {
            HotkeySpec spec;
            if (::GetKeyState(VK_CONTROL) & 0x8000) spec.modifiers |= MOD_CONTROL;
            if (::GetKeyState(VK_MENU) & 0x8000) spec.modifiers |= MOD_ALT;
            if (::GetKeyState(VK_SHIFT) & 0x8000) spec.modifiers |= MOD_SHIFT;
            if ((::GetKeyState(VK_LWIN) | ::GetKeyState(VK_RWIN)) & 0x8000) spec.modifiers |= MOD_WIN;
            spec.virtualKey = key;
            spec.valid = true;
            if (spec.modifiers != 0) {
                const std::wstring text = DescribeHotkey(spec);
                ::SetWindowTextW(field, text.c_str());
                if (auto* context = reinterpret_cast<SettingsContext*>(refData)) {
                    context->values.hotkey = text;
                }
            }
            return 0;
        }
    }
    return ::DefSubclassProc(field, message, wParam, lParam);
}

void ApplyWindowOpacity(HWND window, int percent) {
    if (!window) return;
    const LONG_PTR style = ::GetWindowLongPtrW(window, GWL_EXSTYLE);
    if ((style & WS_EX_LAYERED) == 0) {
        ::SetWindowLongPtrW(window, GWL_EXSTYLE, style | WS_EX_LAYERED);
    }
    const int clamped = std::clamp(percent, kMinOpacity, kMaxOpacity);
    const BYTE alpha = static_cast<BYTE>(std::lround(clamped * 255.0 / 100.0));
    ::SetLayeredWindowAttributes(window, 0, alpha, LWA_ALPHA);
}

INT_PTR CALLBACK SettingsProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    SettingsContext* context = g_settingsContext;

    switch (message) {
    case WM_INITDIALOG: {
        context = reinterpret_cast<SettingsContext*>(lParam);
        g_settingsContext = context;
        context->font = MakeDialogFont(dialog);
        ApplyUiFont(dialog, context->font);

        const int mode = context->values.themeMode;
        const int checked = mode == 1 ? IDC_SET_THEME_LIGHT
                                      : (mode == 2 ? IDC_SET_THEME_DARK : IDC_SET_THEME_SYSTEM);
        ::CheckRadioButton(dialog, IDC_SET_THEME_SYSTEM, IDC_SET_THEME_DARK, checked);
        const int styleId = context->values.style == 2   ? IDC_SET_STYLE_LAVENDER
                            : context->values.style == 1 ? IDC_SET_STYLE_GLASS
                                                         : IDC_SET_STYLE_CLASSIC;
        ::CheckRadioButton(dialog, IDC_SET_STYLE_CLASSIC, IDC_SET_STYLE_LAVENDER, styleId);
        ::CheckDlgButton(dialog, IDC_SET_AUTOSTART,
                         context->values.autoStart ? BST_CHECKED : BST_UNCHECKED);
        ::CheckDlgButton(dialog, IDC_SET_HIDE,
                         context->values.hideAfterLaunch ? BST_CHECKED : BST_UNCHECKED);
        ::CheckDlgButton(dialog, IDC_SET_HOTKEY_ON,
                         context->values.hotkeyEnabled ? BST_CHECKED : BST_UNCHECKED);
        ::SetDlgItemTextW(dialog, IDC_SET_HOTKEY, context->values.hotkey.c_str());

        context->originalOpacity = context->values.opacity;
        if (HWND slider = ::GetDlgItem(dialog, IDC_SET_OPACITY)) {
            g_slider = SliderState();
            g_slider.hwnd = slider;
            g_slider.dialog = dialog;
            g_slider.value = std::clamp(context->values.opacity, kSliderMin, kSliderMax);
            ::SetWindowSubclass(slider, &OpacitySliderProc,
                                reinterpret_cast<UINT_PTR>(&OpacitySliderProc), 0);
        }
        SyncOpacityControls(dialog, context->values.opacity);
        if (HWND field = ::GetDlgItem(dialog, IDC_SET_HOTKEY)) {
            ::SetWindowSubclass(field, &HotkeyFieldProc,
                                reinterpret_cast<UINT_PTR>(&HotkeyFieldProc),
                                reinterpret_cast<DWORD_PTR>(context));
        }
        ::EnableWindow(::GetDlgItem(dialog, IDC_SET_HOTKEY), context->values.hotkeyEnabled);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_SET_OPACITY_VALUE:
            if (HIWORD(wParam) == EN_CHANGE && context) {
                const int value = ReadOpacityEdit(dialog);
                g_slider.dialog = dialog;
                SliderSetValue(value);
                ApplyWindowOpacity(::GetParent(dialog), value);
            }
            return TRUE;
        case IDC_SET_HOTKEY_ON: {
            const bool on = ::IsDlgButtonChecked(dialog, IDC_SET_HOTKEY_ON) == BST_CHECKED;
            ::EnableWindow(::GetDlgItem(dialog, IDC_SET_HOTKEY), on);
            return TRUE;
        }
        case IDOK: {
            if (!context) return TRUE;
            context->values.hotkeyEnabled =
                ::IsDlgButtonChecked(dialog, IDC_SET_HOTKEY_ON) == BST_CHECKED;
            context->values.themeMode =
                ::IsDlgButtonChecked(dialog, IDC_SET_THEME_LIGHT) == BST_CHECKED
                    ? 1
                    : (::IsDlgButtonChecked(dialog, IDC_SET_THEME_DARK) == BST_CHECKED ? 2 : 0);
            context->values.style =
                ::IsDlgButtonChecked(dialog, IDC_SET_STYLE_LAVENDER) == BST_CHECKED ? 2
                : ::IsDlgButtonChecked(dialog, IDC_SET_STYLE_GLASS) == BST_CHECKED ? 1
                                                                                  : 0;
            context->values.opacity = ReadOpacityEdit(dialog);
            context->values.autoStart = ::IsDlgButtonChecked(dialog, IDC_SET_AUTOSTART) == BST_CHECKED;
            context->values.hideAfterLaunch = ::IsDlgButtonChecked(dialog, IDC_SET_HIDE) == BST_CHECKED;
            ::EndDialog(dialog, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            ::EndDialog(dialog, IDCANCEL);
            return TRUE;
        default:
            break;
        }
        return FALSE;
    case WM_CLOSE:
        ::EndDialog(dialog, IDCANCEL);
        return TRUE;
    case WM_DESTROY:
        if (context && context->font) {
            ::DeleteObject(context->font);
            context->font = nullptr;
        }
        return FALSE;
    default:
        break;
    }
    return FALSE;
}

bool SettingsDialog(HWND owner, SettingsValues& values) {
    SettingsContext context;
    context.values = values;
    const INT_PTR result = ::DialogBoxParamW(::GetModuleHandleW(nullptr),
                                             MAKEINTRESOURCEW(IDD_SETTINGS), owner, &SettingsProc,
                                             reinterpret_cast<LPARAM>(&context));
    if (result != IDOK) return false;
    values = context.values;
    return true;
}

// Public wrappers so the themed panels can reuse the same pickers.
std::wstring PickPath(HWND owner, bool folders, const wchar_t* title, const wchar_t* filter) {
    return PickPathImpl(owner, folders, title, filter);
}

std::wstring PickIconPath(HWND owner) {
    static const wchar_t kIconFilter[] = L"*.ico;*.png;*.bmp;*.jpg;*.exe;*.dll";
    return PickPathImpl(owner, false, L"\u9009\u62e9\u56fe\u6807", kIconFilter);
}

} // namespace tb::ui
