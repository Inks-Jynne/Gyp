#include "MainWindow.h"

#include "app/DebugLog.h"
#include "app/Resource.h"
#include "core/AppPaths.h"
#include "core/Utf.h"
#include "platform/AutoStart.h"
#include "platform/Hotkey.h"
#include "platform/Launcher.h"
#include "platform/ShellLink.h"
#include "ui/AboutBox.h"
#include "ui/EditPanels.h"
#include "platform/UpdateDownload.h"
#include "ui/SettingsPanel.h"
#include "ui/UpdatePanel.h"
#include "ui/CategoryPicker.h"
#include "ui/ContextMenu.h"
#include "ui/Dialogs.h"

#include <commctrl.h>
#include <d2d1helper.h>
#include <mmsystem.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace tb {

namespace {
// Optional frame-time probe (GYP_PROFILE=1): appends one line per slow frame so
// animation smoothness can be measured instead of guessed.
void LogSlowFrame(double ms, const char* theme) {
    wchar_t temp[MAX_PATH]{};
    if (::GetTempPathW(MAX_PATH, temp) == 0) return;
    const std::wstring path = std::wstring(temp) + L"gyp-frames.log";
    HANDLE file = ::CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                                OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    char line[128]{};
    ::sprintf_s(line, "%.1f ms  %s\r\n", ms, theme);
    DWORD written = 0;
    ::WriteFile(file, line, static_cast<DWORD>(::strlen(line)), &written, nullptr);
    ::CloseHandle(file);
}
} // namespace
namespace {

ui::MenuEntry MakeEntry(const wchar_t* label, const wchar_t* accel, UINT_PTR id, bool enabled = true,
                        bool danger = false, bool checked = false) {
    ui::MenuEntry entry;
    entry.label = label ? label : L"";
    entry.accel = accel ? accel : L"";
    entry.id = id;
    entry.enabled = enabled;
    entry.danger = danger;
    entry.checked = checked;
    return entry;
}

ui::MenuEntry MakeSeparator() {
    ui::MenuEntry entry;
    entry.separator = true;
    return entry;
}

constexpr float kTitleHeight = 40.0f;
constexpr float kSidebarWidth = 116.0f;  // ~6 CJK characters at 13 px
constexpr float kCaptionButtonWidth = 46.0f;
constexpr float kMinWidth = 480.0f;
constexpr float kMinHeight = 320.0f;
constexpr UINT_PTR kAnimationTimer = 1;
constexpr UINT_PTR kDropWatchTimer = 9;  // clears a stuck external-drop frame
constexpr UINT_PTR kSaveWatchTimer = 2;
constexpr UINT_PTR kSaveDebounceTimer = 12;  // coalesces rapid model changes

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif

std::wstring ToLowerExtension(const std::wstring& path) {
    const size_t dot = path.find_last_of(L'.');
    const size_t slash = path.find_last_of(L"\\/");
    if (dot == std::wstring::npos) return std::wstring();
    if (slash != std::wstring::npos && dot < slash) return std::wstring();
    std::wstring ext = path.substr(dot);
    ::CharLowerBuffW(ext.data(), static_cast<DWORD>(ext.size()));
    return ext;
}

std::wstring FileNameOf(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    std::wstring name = (slash == std::wstring::npos) ? path : path.substr(slash + 1);
    const size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0) name.resize(dot);
    return name;
}

} // namespace

MainWindow::MainWindow() = default;

MainWindow::~MainWindow() {
    aliveFlag_->store(false);
    iconLoader_.Stop();
}

bool MainWindow::RegisterWindowClass() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &MainWindow::WindowProcedure;
    wc.hInstance = instance_;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = appIconLarge_;
    wc.hIconSm = appIconSmall_;
    wc.hbrBackground = nullptr;
    wc.lpszClassName = ClassName();
    return ::RegisterClassExW(&wc) != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

bool MainWindow::Create(HINSTANCE instance, bool silent) {
    instance_ = instance;
    silent_ = silent;

    if (FAILED(::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&d2dFactory_))) ||
        !d2dFactory_) {
        return false;
    }
    if (FAILED(::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                     reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf()))) ||
        !dwriteFactory_) {
        return false;
    }

    theme_ = Theme::Detect();
    dpi_ = ::GetDpiForSystem();
    scale_ = static_cast<float>(dpi_) / 96.0f;
    iconPx_ = IconLoader::BucketForScale(scale_);
    if (!fonts_.Create(dwriteFactory_.Get(), scale_)) return false;

    const int smallCx = ::GetSystemMetrics(SM_CXSMICON);
    const int smallCy = ::GetSystemMetrics(SM_CYSMICON);
    const int largeCx = ::GetSystemMetrics(SM_CXICON);
    const int largeCy = ::GetSystemMetrics(SM_CYICON);
    appIconSmall_ = static_cast<HICON>(::LoadImageW(instance_, MAKEINTRESOURCEW(IDI_APP_ICON),
                                                    IMAGE_ICON, smallCx, smallCy, LR_DEFAULTCOLOR));
    appIconLarge_ = static_cast<HICON>(::LoadImageW(instance_, MAKEINTRESOURCEW(IDI_APP_ICON),
                                                    IMAGE_ICON, largeCx, largeCy, LR_DEFAULTCOLOR));

    if (!RegisterWindowClass()) return false;

    LoadData();
    // The stored theme preference can only be honoured once settings are loaded.
    ApplyTheme();

    RECT rect = InitialWindowRect();
    window_ = ::CreateWindowExW(0, ClassName(), L"Gyp",
                                (WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX), rect.left, rect.top,
                                rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr,
                                instance_, this);
    if (!window_) return false;

    ui::ApplyWindowOpacity(window_, model_.GetSettings().opacity);

    // Force the non-client calculation so the caption disappears immediately.
    ::SetWindowPos(window_, nullptr, 0, 0, 0, 0,
                   SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

    sidebar_.Attach(this);
    grid_.Attach(this);
    grid_.SyncCategoryId();

    model_.SetChangeHandler([this] { OnModelChanged(); });

    showExistingMessage_ = ::RegisterWindowMessageW(L"Gyp.ShowMainWindow");
    taskbarCreatedMessage_ = ::RegisterWindowMessageW(L"TaskbarCreated");

    tray_.Add(window_, kMsgTray, appIconSmall_, L"Gyp");
    UpdateTrayIcon(true);

    dropTarget_ = ComPtr<DropTarget>(new DropTarget(this));
    ::RegisterDragDrop(window_, dropTarget_.Get());

    iconLoader_.Start(window_, kMsgIconReady);
    RegisterGlobalHotkey();

    UpdateLayout();
    if (!silent_) ShowFromTray();
    return true;
}

void MainWindow::LoadData() {
    LoadReport report;
    store_.Load(model_, report);

    if (report.tooNew) {
        dlg::Info(nullptr, L"Gyp", report.detail);
    } else if (report.usedBackup) {
        dlg::Info(nullptr, L"Gyp",
                  report.detail + L"\n\n\u4e0a\u4e00\u6b21\u7684\u6570\u636e\u5df2\u6062\u590d\u3002");
    } else if (report.corrupt) {
        std::wstring text = L"data.json \u65e0\u6cd5\u8bfb\u53d6\uff0c\u5df2\u4ee5\u7a7a\u6570\u636e\u542f\u52a8\u3002";
        if (!report.corruptCopy.empty()) text += L"\n\n\u635f\u574f\u6587\u4ef6\u5df2\u4fdd\u7559\u4e3a\uff1a\n" + report.corruptCopy;
        dlg::Error(nullptr, L"Gyp", text);
    }

    if (!report.loaded) {
        model_.GetSettings().winW = 0;
        model_.GetSettings().winH = 0;
    }

    // The default geometry changed (550x360, centred). Older files carry a rect
    // from the previous default, so drop it once and let the new default apply.
    Settings& settings = model_.GetSettings();
    if (settings.layoutVersion < 1) {
        settings.layoutVersion = 1;
        settings.winX = 0;
        settings.winY = 0;
        settings.winW = 0;
        settings.winH = 0;
    }

    model_.NormalizeAfterLoad();
    if (model_.GetSettings().lastCategoryId.empty() && !model_.Categories().empty()) {
        model_.GetSettings().lastCategoryId = model_.Categories().front().id;
    }
}

RECT MainWindow::InitialWindowRect() const {
    const Settings& settings = model_.GetSettings();
    int width = settings.winW;
    int height = settings.winH;
    if (width <= 0 || height <= 0) {
        width = static_cast<int>(550.0f * scale_ + 0.5f);
        height = static_cast<int>(360.0f * scale_ + 0.5f);
    }
    RECT rect{settings.winX, settings.winY, settings.winX + width, settings.winY + height};

    bool visible = settings.winX != 0 || settings.winY != 0;
    HMONITOR monitor = ::MonitorFromRect(&rect, MONITOR_DEFAULTTONULL);
    if (!visible || !monitor) {
        // Centre on the primary monitor's work area.
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &rect, 0);
        info.rcWork = rect;
        const int left = info.rcWork.left + ((info.rcWork.right - info.rcWork.left) - width) / 2;
        const int top = info.rcWork.top + ((info.rcWork.bottom - info.rcWork.top) - height) / 2;
        rect = RECT{left, top, left + width, top + height};
    }
    return rect;
}

int MainWindow::CurrentCategoryIndex() const {
    const int index = model_.CategoryIndex(model_.GetSettings().lastCategoryId);
    if (index >= 0) return index;
    return model_.Categories().empty() ? -1 : 0;
}

const Category* MainWindow::CurrentCategory() const {
    const int index = CurrentCategoryIndex();
    if (index < 0 || index >= static_cast<int>(model_.Categories().size())) return nullptr;
    return &model_.Categories()[static_cast<size_t>(index)];
}

const std::vector<Item>& MainWindow::CurrentItems() const {
    static const std::vector<Item> kEmpty;
    const Category* category = CurrentCategory();
    return category ? category->items : kEmpty;
}

void MainWindow::SelectCategory(int index) {
    const auto& categories = model_.Categories();
    if (index < 0 || index >= static_cast<int>(categories.size())) return;
    const std::wstring& id = categories[static_cast<size_t>(index)].id;
    const bool changed = model_.GetSettings().lastCategoryId != id;
    if (changed) {
        model_.GetSettings().lastCategoryId = id;
        ScheduleSave();
    }
    // Re-selecting the same category must not throw away the grid's scroll and
    // layout: that reset is what made the selection look stale until a wheel event.
    if (changed) grid_.OnCategoryChanged();
    sidebar_.EnsureIndexVisible(index);
    sidebar_.RepaintRequested();
    RequestAnimationFrame();
    Repaint();
}

void MainWindow::SelectCategoryById(const std::wstring& id) {
    const auto& categories = model_.Categories();
    for (int i = 0; i < static_cast<int>(categories.size()); ++i) {
        if (categories[static_cast<size_t>(i)].id == id) {
            SelectCategory(i);
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// layout / device resources
// ---------------------------------------------------------------------------

float MainWindow::SidebarWidth() const {
    const int stored = model_.GetSettings().sidebarWidth;
    const float base = stored > 0 ? static_cast<float>(stored) : kSidebarWidth;
    return std::clamp(base * scale_, 96.0f * scale_, 320.0f * scale_);
}

bool MainWindow::SidebarEdgeHit(POINT clientPt) const {
    if (!window_) return false;
    if (static_cast<float>(clientPt.y) < kTitleHeight * scale_) return false;
    const float edge = SidebarWidth();
    const float x = static_cast<float>(clientPt.x);
    return x >= edge - 5.0f * scale_ && x <= edge + 2.0f * scale_;
}

void MainWindow::UpdateLayout() {
    if (!window_) return;
    RECT client{};
    ::GetClientRect(window_, &client);
    const float titleHeight = kTitleHeight * scale_;
    const float sidebarWidth = SidebarWidth();
    const float width = static_cast<float>(client.right);
    const float height = static_cast<float>(client.bottom);

    sidebar_.SetLayoutRect(D2D1::RectF(0.0f, titleHeight, sidebarWidth, height));
    grid_.SetLayoutRect(D2D1::RectF(sidebarWidth, titleHeight, width, height));
}

bool MainWindow::EnsureDeviceResources() {
    if (!window_ || !d2dFactory_) return false;
    RECT client{};
    ::GetClientRect(window_, &client);
    if (client.right <= 0 || client.bottom <= 0) return false;

    if (!renderTarget_) {
        const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), 96.0f, 96.0f,
            D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT);
        const HRESULT hr = d2dFactory_->CreateHwndRenderTarget(
            properties,
            D2D1::HwndRenderTargetProperties(window_,
                                             D2D1::SizeU(static_cast<UINT32>(client.right),
                                                         static_cast<UINT32>(client.bottom)),
                                             D2D1_PRESENT_OPTIONS_IMMEDIATELY),
            &renderTarget_);
        if (FAILED(hr) || !renderTarget_) return false;
        renderTarget_->SetDpi(96.0f, 96.0f);
        grid_.OnScaleChanged();
    } else {
        const D2D1_SIZE_U size = renderTarget_->GetPixelSize();
        if (size.width != static_cast<UINT32>(client.right) ||
            size.height != static_cast<UINT32>(client.bottom)) {
            renderTarget_->Resize(D2D1::SizeU(static_cast<UINT32>(client.right),
                                              static_cast<UINT32>(client.bottom)));
        }
    }
    return true;
}

void MainWindow::DiscardDeviceResources() {
    renderTarget_.Reset();
    grid_.OnScaleChanged();
}

ComPtr<ID2D1SolidColorBrush> MainWindow::Brush(const D2D1_COLOR_F& color) {
    ComPtr<ID2D1SolidColorBrush> brush;
    if (renderTarget_) renderTarget_->CreateSolidColorBrush(color, &brush);
    return brush;
}

void MainWindow::Repaint() {
    if (window_) ::InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::RequestAnimationFrame() {
    if (!window_) return;
    if (!animationsEnabled_) {
        // "Show animations in Windows" is off: jump straight to the final state.
        grid_.SnapToLayout(CurrentItems());
        sidebar_.SnapToLayout();
        Repaint();
        return;
    }
    frameRequested_ = true;
    if (!animationTimer_) {
        lastAnimationTick_ = ::GetTickCount64();
        // Without this Windows rounds WM_TIMER up to the ~15.6 ms clock tick,
        // so a 16 ms interval actually fires at 16..31 ms and the motion stutters.
        ::timeBeginPeriod(1);
        animationTimer_ = ::SetTimer(window_, kAnimationTimer, 15, nullptr);
    }
}

void MainWindow::StopAnimationTimer() {
    if (animationTimer_ && window_) {
        ::KillTimer(window_, kAnimationTimer);
    }
    if (animationTimer_) ::timeEndPeriod(1);
    animationTimer_ = 0;
}

void MainWindow::TickAnimation() {
    // Anything that asks for a frame while this one runs keeps the timer alive.
    frameRequested_ = false;
    const ULONGLONG now = ::GetTickCount64();
    static ULONGLONG lastFrame = 0;
    static bool profiling = false;
    static bool profiled = false;
    if (!profiled) {
        profiled = true;
        wchar_t flag[8]{};
        profiling = ::GetEnvironmentVariableW(L"GYP_PROFILE", flag, 8) > 0;
    }
    if (profiling && lastFrame != 0) {
        const double ms = static_cast<double>(now - lastFrame);
        if (ms > 8.0) {
            LogSlowFrame(ms, theme_.jelly ? "jelly" : (theme_.lavender ? "lavender" : (theme_.glass ? "glass" : "classic")));
        }
    }
    lastFrame = now;
    float dt = static_cast<float>(now - lastAnimationTick_) / 1000.0f;
    lastAnimationTick_ = now;
    dt = std::clamp(dt, 0.001f, 0.033f);

    const std::vector<Item>& items = CurrentItems();
    bool active = grid_.Animate(dt, items);
    active = sidebar_.Animate(dt) || active;
    if (!iconsWarmed_) {
        iconsWarmed_ = true;
        std::vector<Item> all;
        for (const Category& category : model_.Categories()) {
            for (const Item& item : category.items) all.push_back(item);
        }
        grid_.QueueIconWarmup(all);
    }

    if (platform::UpdateDownloadActive()) {
        active = true;  // keeps the update chip ticking
    } else if (platform::UpdateDownloadFinished() && !updateRelaunchStarted_) {
        // Downloaded: let the tick mark show for a beat, then hand over to the
        // update script and restart into the new build.
        if (updateFinishedAt_ == 0) updateFinishedAt_ = now;
        if (now - updateFinishedAt_ > 1200) {
            ApplyDownloadedUpdate(platform::UpdateDownloadPath());
        }
        active = true;
    }
    Repaint();
    if (!active && !frameRequested_) {
        // Nothing left to animate and nobody asked for another frame.
        StopAnimationTimer();
        Repaint();
    }
}

// ---------------------------------------------------------------------------
// painting
// ---------------------------------------------------------------------------

// The simplified logo mark: four flat squares on the 16px grid (logo spec §5).
// Drawn rather than blitted, so it stays crisp at any DPI and follows the theme.
void MainWindow::PaintBrandMark(ID2D1RenderTarget* target, float left, float top, float size) {
    if (!target) return;
    // 256-base geometry: plate 116, offset 44, radius 32, centred in the canvas.
    const float plate = size * (116.0f / 256.0f);
    const float offset = size * (44.0f / 256.0f);
    const float radius = size * (32.0f / 256.0f);
    const float margin = (size - plate - offset) * 0.5f;
    const float backLeft = left + margin;
    const float backTop = top + margin;
    const float frontLeft = backLeft + offset;
    const float frontTop = backTop + offset;

    auto backBrush = Brush(theme_.dark ? ColorFromHex(0x46527A) : ColorFromHex(0xBECCE8));
    if (!backBrush) return;

    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> frontBrush;
    const D2D1_GRADIENT_STOP stops[2] = {
        {0.0f, ColorFromHex(0x5B93FF)},
        {1.0f, ColorFromHex(0x2C5CE0)},
    };
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stopCollection;
    if (SUCCEEDED(target->CreateGradientStopCollection(stops, 2, D2D1_GAMMA_2_2,
                                                       D2D1_EXTEND_MODE_CLAMP, &stopCollection)) &&
        stopCollection) {
        target->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(frontLeft, frontTop),
                                                D2D1::Point2F(frontLeft, frontTop + plate)),
            stopCollection.Get(), &frontBrush);
    }
    auto frontFallback = frontBrush ? nullptr : Brush(ColorFromHex(0x3B7BF6));
    ID2D1Brush* front = frontBrush ? static_cast<ID2D1Brush*>(frontBrush.Get())
                                   : static_cast<ID2D1Brush*>(frontFallback.Get());
    if (!front) return;

    target->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(backLeft, backTop, backLeft + plate, backTop + plate),
                          radius, radius),
        backBrush.Get());
    target->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(frontLeft, frontTop, frontLeft + plate, frontTop + plate),
                          radius, radius),
        front);
}

void MainWindow::PaintGlassBackdrop(ID2D1RenderTarget* target) {
    if (!target) return;
    RECT client{};
    ::GetClientRect(window_, &client);
    const float width = static_cast<float>(std::max<LONG>(1, client.right));
    const float height = static_cast<float>(std::max<LONG>(1, client.bottom));

    // Three very large, low-saturation lights: mist blue upper left, pale violet
    // lower right, a little icy cyan in between. They only soften the base;
    // the icon area stays clean because the stops fade out early.
    struct Blob {
        D2D1_COLOR_F colour;
        D2D1_POINT_2F centre;
        float radius;
    };
    const Blob blobs[3] = {
        {theme_.blobBlue, D2D1::Point2F(width * 0.02f, height * -0.02f), width * 0.95f},
        {theme_.blobViolet, D2D1::Point2F(width * 1.02f, height * 1.04f), width * 0.98f},
        {theme_.blobCyan, D2D1::Point2F(width * 0.62f, height * 0.18f), width * 0.55f},
    };

    if (theme_.lavender) {
        // A diagonal ice-white -> lavender wash first, so the purple has a clear
        // direction instead of only living in the corners. It reaches the middle
        // of the window and the lower half of the rail.
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> sweepStops;
        const D2D1_GRADIENT_STOP sweepLight[4] = {
            {0.00f, ColorFromHex(0xF8FAFF)},
            {0.38f, ColorFromHex(0xF4F6FF)},
            {0.66f, ColorFromHex(0xF0ECFC)},
            {1.00f, ColorFromHex(0xE9DDF9)},
        };
        // 冰浅紫 in dark mode gets its own deep violet sweep. Reusing the light
        // stops here painted an almost white sheet under pale text.
        const D2D1_GRADIENT_STOP sweepDark[4] = {
            {0.00f, ColorFromHex(0x141225)},
            {0.42f, ColorFromHex(0x1A1831)},
            {0.72f, ColorFromHex(0x221D38)},
            {1.00f, ColorFromHex(0x29203C)},
        };
        const D2D1_GRADIENT_STOP* sweep = theme_.dark ? sweepDark : sweepLight;
        if (SUCCEEDED(target->CreateGradientStopCollection(sweep, 4, D2D1_GAMMA_2_2,
                                                          D2D1_EXTEND_MODE_CLAMP,
                                                          sweepStops.GetAddressOf())) &&
            sweepStops) {
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> sweepBrush;
            if (SUCCEEDED(target->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.0f, 0.0f),
                                                        D2D1::Point2F(width, height)),
                    sweepStops.Get(), sweepBrush.GetAddressOf())) &&
                sweepBrush) {
                target->FillRectangle(D2D1::RectF(0.0f, 0.0f, width, height), sweepBrush.Get());
            }
        }
    }

    for (const Blob& blob : blobs) {
        const D2D1_GRADIENT_STOP stops[3] = {
            {0.0f, blob.colour},
            {0.55f, ColorWithAlpha(blob.colour, blob.colour.a * 0.55f)},
            {1.0f, ColorWithAlpha(blob.colour, 0.0f)},
        };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> collection;
        if (FAILED(target->CreateGradientStopCollection(stops, 3, D2D1_GAMMA_2_2,
                                                        D2D1_EXTEND_MODE_CLAMP, &collection)) ||
            !collection) {
            continue;
        }
        Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> brush;
        if (FAILED(target->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(blob.centre, D2D1::Point2F(0.0f, 0.0f),
                                                    blob.radius, blob.radius),
                collection.Get(), &brush)) ||
            !brush) {
            continue;
        }
        target->FillRectangle(D2D1::RectF(0.0f, 0.0f, width, height), brush.Get());
    }
}

namespace {
constexpr float kUndoBarHeight = 36.0f;
constexpr float kUndoBarWidth = 380.0f;
constexpr float kUndoButtonWidth = 64.0f;
constexpr float kUndoButtonHeight = 24.0f;
constexpr float kUndoPad = 12.0f;   // bar inner padding
constexpr float kUndoGap = 12.0f;   // message -> button
}

D2D1_RECT_F MainWindow::UndoBarRect() const {
    RECT client{};
    if (!window_ || !::GetClientRect(window_, &client)) return D2D1::RectF();
    const float width = kUndoBarWidth * scale_;
    const float height = kUndoBarHeight * scale_;
    const float cx = static_cast<float>(client.right) * 0.5f;
    const float bottom = static_cast<float>(client.bottom) - 18.0f * scale_;
    return D2D1::RectF(cx - width * 0.5f, bottom - height, cx + width * 0.5f, bottom);
}

D2D1_RECT_F MainWindow::UndoButtonRect() const {
    const D2D1_RECT_F bar = UndoBarRect();
    const float w = kUndoButtonWidth * scale_;
    const float h = kUndoButtonHeight * scale_;
    const float cy = (bar.top + bar.bottom) * 0.5f;
    const float right = bar.right - kUndoPad * scale_;
    return D2D1::RectF(right - w, cy - h * 0.5f, right, cy + h * 0.5f);
}

// Fits 「已移除“…”」 into the message area, dropping characters from the middle so
// the start of the name and its extension survive.
std::wstring MainWindow::UndoMessage(float maxWidth) {
    const std::wstring prefix = L"\u5df2\u79fb\u9664\u201c";
    const std::wstring suffix = L"\u201d";
    if (!DWrite() || !fonts_.caption) return prefix + undoName_ + suffix;

    const auto widthOf = [&](const std::wstring& text) {
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (FAILED(DWrite()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                              fonts_.caption.Get(), 4000.0f, 200.0f,
                                              layout.GetAddressOf())) ||
            !layout) {
            return 0.0f;
        }
        DWRITE_TEXT_METRICS metrics{};
        return SUCCEEDED(layout->GetMetrics(&metrics)) ? metrics.widthIncludingTrailingWhitespace
                                                       : 0.0f;
    };

    std::wstring message = prefix + undoName_ + suffix;
    if (widthOf(message) <= maxWidth || undoName_.size() < 8) return message;

    size_t keepHead = undoName_.size() / 2;
    size_t keepTail = undoName_.size() - keepHead;
    while (keepHead > 3 && keepTail > 4) {
        if (keepHead >= keepTail) {
            --keepHead;
        } else {
            --keepTail;
        }
        const std::wstring shortened =
            undoName_.substr(0, keepHead) + L"\u2026" + undoName_.substr(undoName_.size() - keepTail);
        message = prefix + shortened + suffix;
        if (widthOf(message) <= maxWidth) return message;
    }
    return message;
}

void MainWindow::PaintUndoBar(ID2D1RenderTarget* target) {
    if (!undoVisible_ || !target) return;
    const D2D1_RECT_F bar = UndoBarRect();
    if (bar.right <= bar.left) return;

    auto panel = Brush(ColorWithAlpha(theme_.menuBackground, 0.97f));
    auto border = Brush(theme_.menuBorder);
    auto text = Brush(theme_.text);
    auto accent = Brush(theme_.accent);
    if (!panel || !border || !text || !accent) return;

    target->FillRoundedRectangle(D2D1::RoundedRect(bar, 9.0f * scale_, 9.0f * scale_), panel.Get());
    target->DrawRoundedRectangle(D2D1::RoundedRect(bar, 9.0f * scale_, 9.0f * scale_), border.Get(),
                                 1.0f);
    const D2D1_RECT_F button = UndoButtonRect();
    const float messageLeft = bar.left + kUndoPad * scale_;
    const float messageRight = button.left - kUndoGap * scale_;
    if (fonts_.caption) {
        const std::wstring message = UndoMessage(messageRight - messageLeft);
        target->DrawTextW(message.c_str(), static_cast<UINT32>(message.size()), fonts_.caption.Get(),
                          D2D1::RectF(messageLeft, bar.top, messageRight, bar.bottom), text.Get());
    }

    // 撤销: accent text on a transparent ground, a soft pill on hover, a thin ring
    // while the keyboard focus is on it. The whole rect is clickable.
    if (undoHover_) {
        if (auto hover = Brush(theme_.hover)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(button, 6.0f * scale_, 6.0f * scale_),
                                         hover.Get());
        }
    }
    if (undoFocused_) {
        target->DrawRoundedRectangle(D2D1::RoundedRect(button, 6.0f * scale_, 6.0f * scale_),
                                     accent.Get(), 1.0f);
    }
    if (fonts_.caption) {
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (SUCCEEDED(DWrite()->CreateTextLayout(L"\u64a4\u9500", 2, fonts_.caption.Get(),
                                                 button.right - button.left,
                                                 button.bottom - button.top,
                                                 layout.GetAddressOf())) &&
            layout) {
            layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            target->DrawTextLayout(D2D1::Point2F(button.left, button.top), layout.Get(),
                                   accent.Get());
        }
    }
}

D2D1_RECT_F MainWindow::SaveChipRect() const {
    RECT client{};
    if (!window_ || !::GetClientRect(window_, &client)) return D2D1::RectF();
    const bool updating = platform::UpdateDownloadActive() || platform::UpdateDownloadFinished() ||
                          platform::UpdateDownloadFailed();
    const float height = 24.0f * scale_;
    float right = static_cast<float>(client.right) - 2.0f * kCaptionButtonWidth * scale_ -
                  8.0f * scale_;
    if (updating) right -= 40.0f * scale_;
    const float width = 168.0f * scale_;
    const float top = (kTitleHeight * scale_ - height) * 0.5f;
    return D2D1::RectF(right - width, top, right, top + height);
}

bool MainWindow::HitSaveChip(POINT clientPt) const {
    if (!saveFailed_) return false;
    const D2D1_RECT_F rect = SaveChipRect();
    return rect.right > rect.left && static_cast<float>(clientPt.x) >= rect.left &&
           static_cast<float>(clientPt.x) <= rect.right && static_cast<float>(clientPt.y) >= rect.top &&
           static_cast<float>(clientPt.y) <= rect.bottom;
}

void MainWindow::PaintSaveChip(ID2D1RenderTarget* target) {
    if (!saveFailed_ || !target) return;
    const D2D1_RECT_F rect = SaveChipRect();
    if (rect.right <= rect.left) return;
    auto ground = Brush(saveChipHover_ ? theme_.hover : ColorWithAlpha(theme_.menuBackground, 0.90f));
    auto border = Brush(theme_.menuBorder);
    auto warn = Brush(theme_.danger);
    auto accent = Brush(theme_.accent);
    if (!ground || !border || !warn || !accent) return;
    const float radius = 6.0f * scale_;
    const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(rect, radius, radius);
    target->FillRoundedRectangle(pill, ground.Get());
    target->DrawRoundedRectangle(pill, border.Get(), 1.0f);
    if (fonts_.caption) {
        if (auto dot = Brush(theme_.danger)) {
            target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(rect.left + 12.0f * scale_,
                                              (rect.top + rect.bottom) * 0.5f),
                                              2.5f * scale_, 2.5f * scale_),
                               dot.Get());
        }
        const wchar_t* message = L"\u66f4\u6539\u5c1a\u672a\u4fdd\u5b58";
        target->DrawTextW(message, 6, fonts_.caption.Get(),
                          D2D1::RectF(rect.left + 20.0f * scale_, rect.top,
                                      rect.right - 44.0f * scale_, rect.bottom),
                          warn.Get());
        const wchar_t* action = L"\u91cd\u8bd5";
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (SUCCEEDED(DWrite()->CreateTextLayout(action, 2, fonts_.caption.Get(),
                                                 44.0f * scale_, rect.bottom - rect.top,
                                                 layout.GetAddressOf())) &&
            layout) {
            layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            target->DrawTextLayout(D2D1::Point2F(rect.right - 52.0f * scale_, rect.top),
                                   layout.Get(), accent.Get());
        }
    }
}

void MainWindow::PaintTitleBar(ID2D1RenderTarget* target) {
    RECT client{};
    ::GetClientRect(window_, &client);
    const float width = static_cast<float>(client.right);
    const float height = kTitleHeight * scale_;

    // Brand lockup: 18x18 mark at x=14, 8px gap, then the product name.
    const float markSize = 18.0f * scale_;
    PaintBrandMark(target, 14.0f * scale_, (height - markSize) * 0.5f, markSize);

    if (fonts_.caption) {
        auto brush = Brush(theme_.textSecondary);
        const D2D1_RECT_F textRect =
            D2D1::RectF(40.0f * scale_, 0.0f, width - 120.0f * scale_, height);
        const wchar_t* title = L"Gyp";
        target->DrawTextW(title, 3, fonts_.caption.Get(), textRect, brush.Get());
    }

    const float buttonWidth = kCaptionButtonWidth * scale_;
    auto glyphBrush = Brush(theme_.text);
    auto hoverBrush = Brush(theme_.hover);

    // Download indicator: an icon-only pill. No text, so nothing can mis-align,
    // and a hairline progress line along the bottom carries the state.
    if (platform::UpdateDownloadActive() || platform::UpdateDownloadFinished() ||
        platform::UpdateDownloadFailed()) {
        const bool failed = platform::UpdateDownloadFailed();
        const bool done = platform::UpdateDownloadFinished();
        const float progress = platform::UpdateDownloadProgress();

        const float chipHeight = 22.0f * scale_;
        const float chipWidth = 34.0f * scale_;
        const float chipRight = width - 2.0f * buttonWidth - 8.0f * scale_;
        const float chipLeft = chipRight - chipWidth;
        const float chipTop = (height - chipHeight) * 0.5f;
        const D2D1_RECT_F chip = D2D1::RectF(chipLeft, chipTop, chipRight, chipTop + chipHeight);

        // No ground and no border: the indicator sits straight on the title bar,
        // so it reads as part of the surface rather than a floating control.

        const float cx = (chip.left + chip.right) * 0.5f;
        const float cy = (chip.top + chip.bottom) * 0.5f - 0.5f * scale_;
        const D2D1_COLOR_F iconColour =
            done     ? theme_.accent
            : failed ? D2D1::ColorF(theme_.text.r, theme_.text.g, theme_.text.b, 0.55f)
                     : theme_.text;
        if (auto glyph = Brush(iconColour)) {
            if (done) {
                target->DrawLine(D2D1::Point2F(cx - 3.6f * scale_, cy + 0.4f * scale_),
                                 D2D1::Point2F(cx - 1.0f * scale_, cy + 3.0f * scale_),
                                 glyph.Get(), 1.7f * scale_);
                target->DrawLine(D2D1::Point2F(cx - 1.0f * scale_, cy + 3.0f * scale_),
                                 D2D1::Point2F(cx + 4.0f * scale_, cy - 3.0f * scale_),
                                 glyph.Get(), 1.7f * scale_);
            } else if (failed) {
                target->DrawLine(D2D1::Point2F(cx - 3.4f * scale_, cy),
                                 D2D1::Point2F(cx + 3.4f * scale_, cy), glyph.Get(),
                                 1.7f * scale_);
            } else {
                target->DrawLine(D2D1::Point2F(cx, cy - 4.0f * scale_),
                                 D2D1::Point2F(cx, cy + 1.6f * scale_), glyph.Get(),
                                 1.5f * scale_);
                target->DrawLine(D2D1::Point2F(cx - 2.8f * scale_, cy - 0.8f * scale_),
                                 D2D1::Point2F(cx, cy + 2.0f * scale_), glyph.Get(),
                                 1.5f * scale_);
                target->DrawLine(D2D1::Point2F(cx + 2.8f * scale_, cy - 0.8f * scale_),
                                 D2D1::Point2F(cx, cy + 2.0f * scale_), glyph.Get(),
                                 1.5f * scale_);
                target->DrawLine(D2D1::Point2F(cx - 3.4f * scale_, cy + 4.0f * scale_),
                                 D2D1::Point2F(cx + 3.4f * scale_, cy + 4.0f * scale_),
                                 glyph.Get(), 1.5f * scale_);
            }
        }

        if (!done) {
            const float trackLeft = chip.left + 7.0f * scale_;
            const float trackRight = chip.right - 7.0f * scale_;
            const float trackY = chip.bottom - 3.6f * scale_;
            if (auto track = Brush(D2D1::ColorF(theme_.text.r, theme_.text.g, theme_.text.b, 0.12f))) {
                target->FillRoundedRectangle(
                    D2D1::RoundedRect(
                        D2D1::RectF(trackLeft, trackY, trackRight, trackY + 1.5f * scale_),
                        0.75f * scale_, 0.75f * scale_),
                    track.Get());
            }
            if (auto bar = Brush(failed ? theme_.textSecondary : theme_.accent)) {
                const float ratio = progress >= 0.0f ? std::clamp(progress, 0.08f, 1.0f) : 0.35f;
                target->FillRoundedRectangle(
                    D2D1::RoundedRect(
                        D2D1::RectF(trackLeft, trackY,
                                    trackLeft + (trackRight - trackLeft) * ratio,
                                    trackY + 1.5f * scale_),
                        0.75f * scale_, 0.75f * scale_),
                    bar.Get());
            }
        }
    }
    for (int id = 1; id <= 2; ++id) {
        const float x = width - static_cast<float>(3 - id) * buttonWidth;
        const D2D1_RECT_F buttonRect = D2D1::RectF(x, 0.0f, x + buttonWidth, height);
        const bool hot = (titleButtonHover_ == id || titleButtonPressed_ == id);
        const D2D1_RECT_F fill = D2D1::RectF(x + 4.0f * scale_, 6.0f * scale_,
                                             x + buttonWidth - 4.0f * scale_, height - 6.0f * scale_);
        // Close keeps the Windows convention: red field with a white cross. The
        // quiet theme tint is only used for the actions menu.
        if (hot) {
            if (id == 2) {
                if (auto danger = Brush(D2D1::ColorF(0xE81123))) {
                    target->FillRoundedRectangle(
                        D2D1::RoundedRect(fill, 4.0f * scale_, 4.0f * scale_), danger.Get());
                }
            } else {
                target->FillRoundedRectangle(
                    D2D1::RoundedRect(fill, 4.0f * scale_, 4.0f * scale_), hoverBrush.Get());
            }
        }
        // The glyph brush must outlive both DrawLine calls: holding a raw pointer
        // to a temporary ComPtr was a use-after-free that crashed the paint thread
        // the moment the close button was hovered.
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> mark = glyphBrush;
        if (hot && id == 2) mark = Brush(D2D1::ColorF(0xFFFFFF));
        const float cx = buttonRect.left + buttonWidth * 0.5f;
        const float cy = height * 0.5f;
        if (id == 1) {
            const float dot = 1.7f * scale_;
            const float gap = 6.0f * scale_;
            for (int i = -1; i <= 1; ++i) {
                target->FillEllipse(
                    D2D1::Ellipse(D2D1::Point2F(cx + static_cast<float>(i) * gap, cy), dot, dot),
                    mark.Get());
            }
        } else {
            const float d = 4.5f * scale_;
            target->DrawLine(D2D1::Point2F(cx - d, cy - d), D2D1::Point2F(cx + d, cy + d),
                             mark.Get(), 1.2f * scale_);
            target->DrawLine(D2D1::Point2F(cx + d, cy - d), D2D1::Point2F(cx - d, cy + d),
                             mark.Get(), 1.2f * scale_);
        }
    }
}

void MainWindow::Paint() {
    if (!EnsureDeviceResources()) return;
    ID2D1RenderTarget* target = renderTarget_.Get();
    target->BeginDraw();
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->Clear(theme_.windowBackground);
    if (theme_.glass) PaintGlassBackdrop(target);
    PaintTitleBar(target);
    sidebar_.Paint(target, fonts_);
    grid_.Paint(target, fonts_, CurrentItems());
    PaintUndoBar(target);
    PaintSaveChip(target);
    const HRESULT hr = target->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) DiscardDeviceResources();
}

// ---------------------------------------------------------------------------
// input
// ---------------------------------------------------------------------------

bool MainWindow::HitUndoButton(POINT clientPt) const {
    if (!undoVisible_) return false;
    const D2D1_RECT_F button = UndoButtonRect();
    return static_cast<float>(clientPt.x) >= button.left &&
           static_cast<float>(clientPt.x) <= button.right &&
           static_cast<float>(clientPt.y) >= button.top &&
           static_cast<float>(clientPt.y) <= button.bottom;
}

int MainWindow::HitTitleButton(POINT clientPt) const {
    if (!window_) return 0;
    RECT client{};
    ::GetClientRect(window_, &client);
    const float height = kTitleHeight * scale_;
    if (clientPt.y < 0 || static_cast<float>(clientPt.y) > height) return 0;
    const float buttonWidth = kCaptionButtonWidth * scale_;
    const float right = static_cast<float>(client.right);
    const float x = static_cast<float>(clientPt.x);
    if (x >= right - 2.0f * buttonWidth && x < right - buttonWidth) return 1;  // settings
    if (x >= right - buttonWidth) return 2;                                   // close
    return 0;
}

void MainWindow::OnLeftButtonDown(POINT clientPt) {
    ::SetFocus(window_);

    if (HitSaveChip(clientPt)) {
        RetryFailedSave();
        return;
    }
    if (HitUndoButton(clientPt)) {
        UndoRemove();
        return;
    }

    const int button = HitTitleButton(clientPt);
    if (button != 0) {
        titleButtonPressed_ = button;
        ::SetCapture(window_);
        Repaint();
        return;
    }
    if (SidebarEdgeHit(clientPt)) {
        resizingSidebar_ = true;
        resizeStartX_ = clientPt.x;
        resizeStartWidth_ = SidebarWidth();
        ::SetCapture(window_);
        return;
    }
    if (static_cast<float>(clientPt.x) < SidebarWidth() &&
        static_cast<float>(clientPt.y) >= kTitleHeight * scale_) {
        if (sidebar_.OnLeftButtonDown(clientPt)) return;
        return;
    }
    grid_.OnLeftButtonDown(clientPt, CurrentItems());
}

void MainWindow::OnLeftButtonUp(POINT clientPt) {
    if (resizingSidebar_) {
        resizingSidebar_ = false;
        if (::GetCapture() == window_) ::ReleaseCapture();
        SaveImmediately();
        Repaint();
        return;
    }
    if (titleButtonPressed_ != 0) {
        const int pressed = titleButtonPressed_;
        titleButtonPressed_ = 0;
        if (::GetCapture() == window_) ::ReleaseCapture();
        if (HitTitleButton(clientPt) == pressed) {
            if (pressed == 1) {
                ShowTitleMenu();
            } else {
                // Closing hides to the tray (F-22); exit lives in the tray menu.
                HideToTray();
            }
        }
        Repaint();
        return;
    }
    if (sidebar_.OnLeftButtonUp(clientPt)) return;
    (void)0;
    grid_.OnLeftButtonUp(clientPt, CurrentItems());
}

void MainWindow::OnMouseMove(POINT clientPt) {
    if (saveFailed_) {
        const bool over = HitSaveChip(clientPt);
        if (over != saveChipHover_) {
            saveChipHover_ = over;
            Repaint();
        }
    }
    if (undoVisible_) {
        const bool over = HitUndoButton(clientPt);
        if (over != undoHover_) {
            undoHover_ = over;
            Repaint();
        }
    }
    if (resizingSidebar_) {
        const float wanted = resizeStartWidth_ + static_cast<float>(clientPt.x - resizeStartX_);
        const float clamped = std::clamp(wanted, 96.0f * scale_, 320.0f * scale_);
        const int stored = static_cast<int>(std::lround(clamped / scale_));
        if (stored != model_.GetSettings().sidebarWidth) {
            model_.GetSettings().sidebarWidth = stored;
            UpdateLayout();
            ScheduleSave();
            Repaint();
        }
        return;
    }
    if (!trackingMouse_) {
        TRACKMOUSEEVENT track{};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE;
        track.hwndTrack = window_;
        ::TrackMouseEvent(&track);
        trackingMouse_ = true;
    }
    const int button = HitTitleButton(clientPt);
    if (button != titleButtonHover_) {
        titleButtonHover_ = button;
        Repaint();
    }
    sidebar_.OnMouseMove(clientPt);
    grid_.OnMouseMove(clientPt, CurrentItems());
}

void MainWindow::OnMouseLeave() {
    trackingMouse_ = false;
    if (titleButtonHover_ != 0) {
        titleButtonHover_ = 0;
        Repaint();
    }
    sidebar_.OnMouseLeave();
    grid_.OnMouseLeave();
}

void MainWindow::OnKeyDown(WPARAM key, bool ctrl, bool shift) {
    if (key == 'S' && ctrl) {
        SaveImmediately();
        return;
    }
    if (undoVisible_) {
        if ((key == 'Z' && ctrl) || ((key == VK_RETURN || key == VK_SPACE) && undoFocused_)) {
            UndoRemove();
            return;
        }
        if (key == VK_TAB) {
            undoFocused_ = !undoFocused_;
            Repaint();
            return;
        }
        if (key == VK_ESCAPE && undoFocused_) {
            undoFocused_ = false;
            Repaint();
            return;
        }
    }
    if (key == VK_ESCAPE) {
        // Esc cancels an in-flight drag first: neither the category rail nor the
        // grid may commit a reorder after the window has been hidden.
        if (sidebar_.IsDragging() || sidebar_.IsSettling()) {
            sidebar_.CancelDrag();
            return;
        }
        if (grid_.IsDragging()) {
            grid_.CancelDrag();
            Repaint();
            return;
        }
        HideToTray();
        return;
    }
    if (key == VK_TAB && ctrl) {
        const int count = static_cast<int>(model_.Categories().size());
        if (count > 0) {
            int index = CurrentCategoryIndex();
            index = shift ? (index - 1 + count) % count : (index + 1) % count;
            SelectCategory(index);
        }
        return;
    }
    grid_.OnKeyDown(key, ctrl, shift, CurrentItems());
}

void MainWindow::OnMouseWheel(POINT clientPt, int delta) {
    if (static_cast<float>(clientPt.x) < SidebarWidth() &&
        static_cast<float>(clientPt.y) >= kTitleHeight * scale_) {
        sidebar_.OnMouseWheel(clientPt, delta);
        return;
    }
    grid_.OnMouseWheel(clientPt, delta, CurrentItems());
}

// ---------------------------------------------------------------------------
// actions
// ---------------------------------------------------------------------------

void MainWindow::ScheduleSave() {
    if (store_.ReadOnly()) return;
    // Serialising the whole model on the UI thread is the expensive part of a
    // switch (measured: ~11 ms at 5k items). Mark dirty and let the debounce timer
    // serialise once, after the clicks stop.
    saveDirty_ = true;
    if (window_) {
        if (saveDebounceTimer_) ::KillTimer(window_, kSaveDebounceTimer);
        saveDebounceTimer_ = ::SetTimer(window_, kSaveDebounceTimer, 300, nullptr);
    }
    if (saveDebounceTimer_) {
        if (window_ && !saveWatchTimer_) {
            saveWatchTimer_ = ::SetTimer(window_, kSaveWatchTimer, 600, nullptr);
        }
        return;
    }
    store_.RequestSave(Store::Serialize(model_));
    // Watch the asynchronous write so a failed save is not silent.
    if (window_ && !saveWatchTimer_) {
        saveWatchTimer_ = ::SetTimer(window_, kSaveWatchTimer, 600, nullptr);
    }
}

void MainWindow::ReportSaveResult() {
    if (store_.ReadOnly()) return;
    if (!store_.LastWriteFailed()) {
        if (saveWatchTimer_) {
            ::KillTimer(window_, kSaveWatchTimer);
            saveWatchTimer_ = 0;
        }
        saveWarned_ = false;
        if (saveFailed_) {
            saveFailed_ = false;
            saveChipHover_ = false;
            Repaint();
        }
        return;
    }
    // A failed attempt is not a frozen UI: the worker keeps the latest snapshot
    // and we surface the state with a retry action instead of blocking the UI.
    if (!saveFailed_) {
        saveFailed_ = true;
        Repaint();
    }
    if (saveWarned_) return;
    saveWarned_ = true;
    tray_.ShowBalloon(L"Gyp",
                      L"\u66f4\u6539\u5c1a\u672a\u4fdd\u5b58\uff08\u78c1\u76d8\u53ea\u8bfb\u6216\u7a7a\u95f4\u4e0d\u8db3\uff09\uff0c\u7a0b\u5e8f\u4f1a\u81ea\u52a8\u91cd\u8bd5\u3002");
}

void MainWindow::SaveImmediately() {
    // Ordinary interactions never wait for the disk. This queues the newest
    // snapshot ahead of the debounce and returns at once.
    if (store_.ReadOnly()) return;
    if (saveDebounceTimer_ && window_) {
        ::KillTimer(window_, kSaveDebounceTimer);
        saveDebounceTimer_ = 0;
    }
    saveDirty_ = false;
    RECT rect{};
    if (window_ && ::GetWindowRect(window_, &rect)) {
        model_.GetSettings().winX = rect.left;
        model_.GetSettings().winY = rect.top;
        model_.GetSettings().winW = std::max<LONG>(1, rect.right - rect.left);
        model_.GetSettings().winH = std::max<LONG>(1, rect.bottom - rect.top);
    }
    store_.RequestSave(Store::Serialize(model_), true);
    if (window_ && !saveWatchTimer_) {
        saveWatchTimer_ = ::SetTimer(window_, kSaveWatchTimer, 600, nullptr);
    }
}

bool MainWindow::SaveOnExit() {
    if (store_.ReadOnly()) return true;
    if (exitFlushed_) return !saveFailed_;
    exitFlushed_ = true;
    if (saveDebounceTimer_ && window_) {
        ::KillTimer(window_, kSaveDebounceTimer);
        saveDebounceTimer_ = 0;
    }
    saveDirty_ = false;
    RECT rect{};
    if (window_ && ::GetWindowRect(window_, &rect)) {
        model_.GetSettings().winX = rect.left;
        model_.GetSettings().winY = rect.top;
        model_.GetSettings().winW = std::max<LONG>(1, rect.right - rect.left);
        model_.GetSettings().winH = std::max<LONG>(1, rect.bottom - rect.top);
    }
    // Bounded best-effort wait: a wedged disk may cost at most the timeout.
    const bool ok = store_.SaveNow(Store::Serialize(model_),
                                   std::chrono::milliseconds(800));
    saveFailed_ = !ok;
    return ok;
}

void MainWindow::RetryFailedSave() {
    if (store_.ReadOnly()) return;
    SaveImmediately();
}

bool MainWindow::EnsureWritable() {
    if (!store_.ReadOnly()) return true;
    dlg::Info(window_, L"Gyp",
              L"\u6b64\u6570\u636e\u7531\u66f4\u65b0\u7248\u672c\u7684 Gyp \u4fdd\u5b58\uff0c\u5f53\u524d\u7248\u672c\u53ea\u80fd\u67e5\u770b\u3002\n\u8bf7\u5347\u7ea7\u5230\u65b0\u7248\u672c\u540e\u518d\u4fee\u6539\u3002");
    return false;
}

void MainWindow::ClearItemDropHighlight() {
    sidebar_.SetDropHighlight(-1);
}

int MainWindow::DropCategoryAt(POINT clientPt, bool* overGrid) const {
    if (overGrid) *overGrid = false;
    if (store_.ReadOnly() || !window_) return -1;
    const int sidebarHit = sidebar_.HitTest(clientPt);
    if (sidebarHit >= 0) return sidebarHit;
    RECT client{};
    if (!::GetClientRect(window_, &client)) return -1;
    const float x = static_cast<float>(clientPt.x);
    const float y = static_cast<float>(clientPt.y);
    if (x >= SidebarWidth() && y >= kTitleHeight * scale_ && x < client.right && y < client.bottom) {
        if (overGrid) *overGrid = true;
        return CurrentCategoryIndex();
    }
    return -1;
}

void MainWindow::OnModelChanged() {
    grid_.OnModelChanged(CurrentItems());
    sidebar_.OnModelChanged();
    ScheduleSave();
    // Deletions and moves shift every following cell; ease them into their new
    // slots instead of letting them jump on the next unrelated repaint.
    RequestAnimationFrame();
    Repaint();
}

void MainWindow::UpdateTrayIcon(bool force) {
    (void)force;
    tray_.SetTooltip(L"Gyp");
}

void MainWindow::RegisterGlobalHotkey() {
    if (!model_.GetSettings().hotkeyEnabled) return;

    // Prefer the stored modifier/virtual-key pair: the display text cannot express
    // every key (punctuation, arrows) and would round-trip badly through parsing.
    HotkeySpec spec;
    const auto& settings = model_.GetSettings();
    if (settings.hotkeyVk > 0) {
        spec.modifiers = static_cast<UINT>(settings.hotkeyMods);
        spec.virtualKey = static_cast<UINT>(settings.hotkeyVk);
        spec.valid = true;
    } else {
        spec = ParseHotkey(settings.hotkey);
    }
    if (!spec.valid) return;
    if (::RegisterHotKey(window_, 1, spec.modifiers | MOD_NOREPEAT, spec.virtualKey)) {
        hotkeyRegistered_ = true;
    } else if (!hotkeyWarned_) {
        hotkeyWarned_ = true;
        tray_.ShowBalloon(L"Gyp",
                          L"\u5168\u5c40\u70ed\u952e " + DescribeHotkey(spec) +
                              L" \u5df2\u88ab\u5176\u4ed6\u7a0b\u5e8f\u5360\u7528\uff0c\u53ef\u901a\u8fc7\u6258\u76d8\u56fe\u6807\u6253\u5f00\u3002");
    }
}

void MainWindow::UnregisterGlobalHotkey() {
    if (hotkeyRegistered_) {
        ::UnregisterHotKey(window_, 1);
        hotkeyRegistered_ = false;
    }
}

void MainWindow::ApplyTheme() {
    theme_ = Theme::Detect(model_.GetSettings().themeMode, model_.GetSettings().style);
    BOOL animations = TRUE;
    if (::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0)) {
        animationsEnabled_ = animations != FALSE;
    }
    if (window_) {
        BOOL dark = theme_.dark ? TRUE : FALSE;
        ::DwmSetWindowAttribute(window_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    }
    Repaint();
}

void MainWindow::ShowFromTray() {
    if (!window_) return;

    // Recovering from the tray must never leave the window in a half-modal or
    // half-dragging state: drop any menu that is still up, forget a stale
    // splitter drag, and make sure the window accepts input again.
    ui::ClosePopupMenu();
    resizingSidebar_ = false;
    sidebar_.CancelDrag();
    grid_.CancelDrag();
    if (::GetCapture() == window_) ::ReleaseCapture();
    ::EnableWindow(window_, TRUE);

    if (::IsIconic(window_)) ::ShowWindow(window_, SW_RESTORE);
    else ::ShowWindow(window_, SW_SHOW);
    ::SetWindowPos(window_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    ::SetForegroundWindow(window_);
    ::SetFocus(window_);
    UpdateLayout();
    Repaint();
}

void MainWindow::HideToTray() {
    if (!window_) return;
    ::ShowWindow(window_, SW_HIDE);
    // Release the D2D/DXGI device while parked in the tray so the idle footprint
    // stays tiny (N-05). Everything is rebuilt from the caches on the next show.
    DiscardDeviceResources();
    StopAnimationTimer();
}

void MainWindow::ToggleFromTray() {
    if (!window_) return;
    if (::IsWindowVisible(window_)) HideToTray();
    else ShowFromTray();
}

void MainWindow::ExitApplication() {
    exiting_ = true;
    if (window_) ::DestroyWindow(window_);
}

// Shortcut editing happens in a modal window (see ui/EditDialogs).
void MainWindow::BeginRenameItem(int index) {
    if (!EnsureWritable()) return;
    const Category* category = CurrentCategory();
    if (!category || index < 0 || index >= static_cast<int>(category->items.size())) return;
    const Item item = category->items[static_cast<size_t>(index)];
    const std::wstring categoryId = category->id;

    grid_.SetSelectedIndex(index);
    Repaint();

    ui::ItemEditValues values;
    values.name = item.name;
    values.target = item.target;
    values.workDir = item.workDir;
    values.args = item.args;
    values.iconPath = item.iconPath;
    values.runAsAdmin = item.runAsAdmin;
    if (!ui::EditItemPanel(window_, DWrite(), theme_, scale_, item, values)) return;

    Item updated = item;
    updated.name = values.name;
    updated.target = values.target;
    updated.workDir = values.workDir;
    updated.args = values.args;
    updated.iconPath = values.iconPath;
    updated.runAsAdmin = values.runAsAdmin;
    if (model_.UpdateItem(categoryId, item.id, updated)) {
        // The icon may have changed; drop both caches so it is re-extracted.
        iconLoader_.Forget(item.id);
        grid_.InvalidateIcon(item.id);
        grid_.OnModelChanged(CurrentItems());
        Repaint();
    }
}

void MainWindow::BeginRenameCategory(int index) {
    if (!EnsureWritable()) return;
    const auto& categories = model_.Categories();
    if (index < 0 || index >= static_cast<int>(categories.size())) return;
    const std::wstring categoryId = categories[static_cast<size_t>(index)].id;
    std::wstring name;
    if (!ui::EditLabelPanel(window_, DWrite(), theme_, scale_,
                            categories[static_cast<size_t>(index)].name, name)) return;
    model_.RenameCategory(categoryId, name);
}
void MainWindow::AddCategory() {
    if (!EnsureWritable()) return;
    std::wstring name;
    if (!ui::CreateCategoryPanel(window_, DWrite(), theme_, scale_, name)) return;

    const std::wstring id = model_.CreateCategory(name);
    sidebar_.OnModelChanged();
    const int index = model_.CategoryIndex(id);
    if (index >= 0) sidebar_.EnsureIndexVisible(index);
    // Reuse the normal "select by id" path so the model, the rail, the grid and
    // the save debounce all agree, then flush so the new id survives a restart.
    SelectCategoryById(id);
    SaveImmediately();
    Repaint();
}

void MainWindow::MoveCategoryTo(int from, int to) {
    if (store_.ReadOnly()) return;
    model_.MoveCategory(from, to);
    ScheduleSave();  // a reorder is worth persisting on its own
}

void MainWindow::MoveItemWithinCurrent(int from, int to) {
    if (store_.ReadOnly()) return;
    const Category* category = CurrentCategory();
    if (!category) return;
    if (model_.MoveItemWithin(category->id, from, to)) {
        // Dropping a tile must not leave it highlighted: the order changed, the
        // user's selection did not (that is a keyboard/click concept).
        grid_.SetSelectedIndex(-1);
        Repaint();
    }
}

void MainWindow::DropItemOnCategory(int itemIndex, int categoryIndex) {
    if (store_.ReadOnly()) return;
    const Category* category = CurrentCategory();
    const auto& categories = model_.Categories();
    if (!category || categoryIndex < 0 || categoryIndex >= static_cast<int>(categories.size())) return;
    if (itemIndex < 0 || itemIndex >= static_cast<int>(category->items.size())) return;
    const std::wstring itemId = category->items[static_cast<size_t>(itemIndex)].id;
    const std::wstring fromId = category->id;
    const std::wstring toId = categories[static_cast<size_t>(categoryIndex)].id;
    if (fromId == toId) return;
    model_.MoveItemToCategory(fromId, itemId, toId, -1);
    sidebar_.SetDropHighlight(-1);
}

void MainWindow::NotifyItemDragMove(POINT clientPt) {
    const int category = sidebar_.HitTest(clientPt);
    // Dropping a tile on its own category is a cancel, not a destination; do not
    // offer it as a highlighted target.
    sidebar_.SetDropHighlight(category >= 0 && category != CurrentCategoryIndex() ? category : -1);
}

bool MainWindow::ItemIsMissing(const Item& item) const {
    // Same rule as the grid: the target may be a file or a folder; for .lnk items
    // the stored copy must still exist as a file.
    if (item.IsLink()) {
        const std::wstring linkPath = paths::ItemLinkPath(item.id);
        if (!paths::FileExists(linkPath)) return true;
        if (!item.target.empty() && !paths::TargetExists(item.target)) return true;
        return false;
    }
    return item.target.empty() || !paths::TargetExists(item.target);
}

void MainWindow::LaunchItemAt(int index) {
    const Category* category = CurrentCategory();
    if (!category || index < 0 || index >= static_cast<int>(category->items.size())) return;
    const Item item = category->items[static_cast<size_t>(index)];

    if (ItemIsMissing(item)) {
        const int choice = dlg::TwoButtons(
            window_, L"Gyp",
            L"\u201c" + item.name + L"\u201d \u7684\u76ee\u6807\u4e0d\u5b58\u5728\uff1a\n" +
                (item.target.empty() ? paths::ItemLinkPath(item.id) : item.target),
            L"\u79fb\u9664", L"\u53d6\u6d88");
        if (choice == 1) DeleteItemAt(index);
        return;
    }

    std::wstring error;
    const LaunchOutcome outcome =
        LaunchItem(item, paths::ItemLinkPath(item.id), false, &error);
    if (outcome == LaunchOutcome::Ok) {
        if (model_.GetSettings().hideAfterLaunch) HideToTray();
    } else if (outcome == LaunchOutcome::Failed) {
        dlg::Error(window_, L"Gyp", L"\u542f\u52a8\u5931\u8d25\uff1a\n" + error);
    }
}

void MainWindow::DeleteItemAt(int index) {
    if (!EnsureWritable()) return;
    const Category* category = CurrentCategory();
    if (!category || index < 0 || index >= static_cast<int>(category->items.size())) return;
    const Item item = category->items[static_cast<size_t>(index)];
    const std::wstring categoryId = category->id;

    model_.RemoveItem(categoryId, item.id);
    iconLoader_.Forget(item.id);

    // The .lnk copy stays on disk until the undo window closes, so 撤销 can bring
    // the entry back exactly where it was.
    undoItem_ = item;
    undoCategoryId_ = categoryId;
    undoIndex_ = index;
    undoSavedLink_ = paths::ItemLinkPath(item.id);
    undoExpiresAt_ = ::GetTickCount64() + kUndoWindowMs;
    undoVisible_ = true;
    undoName_ = item.name;
    if (window_ && !undoTimer_) {
        undoTimer_ = ::SetTimer(window_, kUndoTimer, 120, nullptr);
    }
    Repaint();
}

void MainWindow::CommitUndo() {
    if (!undoVisible_) return;
    if (!undoSavedLink_.empty()) ::DeleteFileW(undoSavedLink_.c_str());
    undoVisible_ = false;
    undoItem_ = Item();
    undoCategoryId_.clear();
    undoName_.clear();
    undoExpiresAt_ = 0;
    if (undoTimer_ && window_) {
        ::KillTimer(window_, kUndoTimer);
        undoTimer_ = 0;
    }
    Repaint();
}

void MainWindow::UndoRemove() {
    if (!EnsureWritable()) return;
    if (!undoVisible_ || undoItem_.id.empty()) return;
    Category* category = model_.FindCategory(undoCategoryId_);
    if (category) {
        // Restore the original position; the link file is still on disk.
        model_.InsertItem(undoCategoryId_, undoItem_, undoIndex_);
        undoVisible_ = false;
        undoItem_ = Item();
        undoCategoryId_.clear();
        undoName_.clear();
        if (undoTimer_ && window_) {
            ::KillTimer(window_, kUndoTimer);
            undoTimer_ = 0;
        }
        SaveImmediately();
        Repaint();
    }
}

void MainWindow::RemoveItemArtifacts(const Item& item) {
    ::DeleteFileW(paths::ItemLinkPath(item.id).c_str());
    iconLoader_.Forget(item.id);
}

void MainWindow::DeleteCategoryAt(int index) {
    if (!EnsureWritable()) return;
    const auto& categories = model_.Categories();
    if (index < 0 || index >= static_cast<int>(categories.size())) return;
    const Category category = categories[static_cast<size_t>(index)];
    if (categories.size() <= 1) return;

    if (!category.items.empty()) {
        const std::wstring text =
            L"\u5220\u9664\u5206\u7c7b\u201c" + category.name + L"\u201d\uff1f\n\n" +
            L"\u5176\u4e2d\u7684 " + std::to_wstring(category.items.size()) +
            L" \u4e2a\u6761\u76ee\u4e5f\u4f1a\u4ece Gyp \u4e2d\u79fb\u9664\uff08\u4e0d\u4f1a\u5220\u9664\u78c1\u76d8\u4e0a\u7684\u6587\u4ef6\uff09\u3002";
        if (!dlg::Confirm(window_, L"Gyp", text, L"\u5220\u9664")) return;
    }
    for (const auto& item : category.items) RemoveItemArtifacts(item);
    model_.DeleteCategory(category.id);
    grid_.OnCategoryChanged();
}

void MainWindow::EnsureSelectionVisible() {
    grid_.EnsureSelectionVisible(CurrentItems());
}

void MainWindow::AddItemsFromDialog(bool folders) {
    if (!EnsureWritable()) return;
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog))) ||
        !dialog) {
        return;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    options |= FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST;
    if (folders) options |= FOS_PICKFOLDERS;
    dialog->SetOptions(options);
    dialog->SetTitle(folders ? L"\u6dfb\u52a0\u6587\u4ef6\u5939" : L"\u6dfb\u52a0\u6587\u4ef6");

    if (FAILED(dialog->Show(window_))) return;
    ComPtr<IShellItemArray> results;
    if (FAILED(dialog->GetResults(&results)) || !results) return;

    DWORD count = 0;
    results->GetCount(&count);
    std::vector<std::wstring> filePaths;
    for (DWORD i = 0; i < count; ++i) {
        ComPtr<IShellItem> item;
        if (FAILED(results->GetItemAt(i, &item)) || !item) continue;
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
            filePaths.emplace_back(path);
            ::CoTaskMemFree(path);
        }
    }
    if (filePaths.empty()) return;
    const Category* category = CurrentCategory();
    BeginAddFiles(std::move(filePaths), category ? category->id : std::wstring());
}

void MainWindow::BeginAddFiles(std::vector<std::wstring> paths, const std::wstring& categoryId) {
    if (store_.ReadOnly()) return;
    if (paths.empty()) return;
    std::wstring target = categoryId;
    if (target.empty()) {
        const Category* category = CurrentCategory();
        if (category) target = category->id;
    }
    if (target.empty()) return;

    auto result = std::make_unique<AddResult>();
    result->categoryId = target;

    struct Job {
        std::wstring path;
        std::wstring id;
    };
    std::vector<Job> jobs;
    jobs.reserve(paths.size());
    for (const auto& path : paths) jobs.push_back(Job{path, model_.TakeItemId()});
    ScheduleSave();

    AddResult* raw = result.release();
    HWND window = window_;
    auto alive = aliveFlag_;

    std::thread([window, alive, jobs = std::move(jobs), raw]() {
        const HRESULT hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        for (const Job& job : jobs) {
            Item item;
            item.id = job.id;
            item.addedAt = static_cast<std::int64_t>(std::time(nullptr));
            const std::wstring extension = ToLowerExtension(job.path);

            if (extension == L".lnk") {
                item.kind = kKindLink;
                const std::wstring copy = paths::ItemLinkPath(job.id);
                if (!CopyFileTo(job.path, copy)) {
                    ++raw->skipped;
                    continue;
                }
                LinkInfo info;
                if (!ReadShortcut(copy, info)) {
                    // Not a readable Shell link: never commit an entry that cannot
                    // launch, and never leave its private copy behind.
                    ::DeleteFileW(copy.c_str());
                    ++raw->skipped;
                    continue;
                }
                // A valid link may have no filesystem target (for example a store
                // app or a shell: folder shortcut). Its private copy is then the
                // identity that both launching and the icon use.
                item.target = info.target;
                item.name = DisplayNameOfPath(job.path);
            } else {
                item.kind = kKindPath;
                item.target = job.path;
                item.name = DisplayNameOfPath(job.path);
            }
            if (item.name.empty()) item.name = FileNameOf(job.path);
            if (item.name.empty()) item.name = L"\u672a\u547d\u540d";
            if (item.name.size() > kMaxItemNameLen) item.name.resize(kMaxItemNameLen);
            raw->items.push_back(std::move(item));
        }
        if (SUCCEEDED(hr)) ::CoUninitialize();
        if (alive->load() && window) ::PostMessageW(window, kMsgAddReady, 0, reinterpret_cast<LPARAM>(raw));
        else delete raw;
    }).detach();
}

void MainWindow::CommitAddedItems(AddResult* result) {
    std::unique_ptr<AddResult> holder(result);
    if (!result) return;
    if (store_.ReadOnly()) {
        // The data became read-only while the copy worker was running: never
        // leave its private shortcut copies behind.
        for (const Item& item : result->items) {
            if (item.IsLink()) ::DeleteFileW(paths::ItemLinkPath(item.id).c_str());
        }
        return;
    }

    std::wstring categoryId = result->categoryId;
    if (!model_.FindCategory(categoryId)) {
        const Category* category = CurrentCategory();
        if (!category) return;
        categoryId = category->id;
    }

    // One insert pass, one change notification, one debounced save: adding 1,000
    // files used to serialise the whole library 1,000 times.
    std::vector<Item> accepted;
    accepted.reserve(result->items.size());
    for (auto& item : result->items) {
        Category* category = model_.FindCategory(categoryId);
        if (!category) break;
        const std::wstring linkCopy = paths::ItemLinkPath(item.id);
        if (item.IsLink() && item.target.empty()) {
            if (paths::FileExists(linkCopy)) {
                accepted.push_back(std::move(item));
                continue;
            }
        }
        bool duplicate = false;
        if (!item.target.empty()) {
            const int existing = model_.IndexOfTarget(categoryId, item.target);
            if (existing >= 0) {
                // F-09: no duplicates inside a category, flash the existing entry.
                grid_.FlashItem(category->items[static_cast<size_t>(existing)].id);
                duplicate = true;
            }
        }
        if (duplicate || item.target.empty()) {
            // A skipped or duplicate link still owns a reserved id: release its
            // private copy so links/ never collects orphaned files.
            if (item.IsLink()) ::DeleteFileW(linkCopy.c_str());
            continue;
        }
        accepted.push_back(std::move(item));
    }
    if (!accepted.empty()) model_.InsertItems(categoryId, accepted);
    if (result->skipped > 0 && window_) {
        dlg::Info(window_, L"Gyp",
                  L"\u6709 " + std::to_wstring(result->skipped) +
                      L" \u4e2a\u5feb\u6377\u65b9\u5f0f\u65e0\u6cd5\u8bfb\u53d6\uff0c\u5df2\u8df3\u8fc7\u3002");
    }
    Repaint();
}

// ---------------------------------------------------------------------------
// context menus
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// context menus
// ---------------------------------------------------------------------------

void MainWindow::ShowItemMenu(int index, POINT screenPt) {
    const Category* category = CurrentCategory();
    const auto& categories = model_.Categories();
    if (!category || index < 0 || index >= static_cast<int>(category->items.size())) return;

    const Item item = category->items[static_cast<size_t>(index)];
    const bool canOpenFolder = !item.target.empty() && paths::FileExists(item.target);

    std::vector<ui::MenuEntry> entries;
    entries.push_back(MakeEntry(L"\u6253\u5f00", L"Enter", 100));
    entries.push_back(MakeEntry(L"\u4ee5\u7ba1\u7406\u5458\u8eab\u4efd\u8fd0\u884c", L"", 101));
    entries.push_back(MakeEntry(L"\u6253\u5f00\u6240\u5728\u4f4d\u7f6e", L"", 102, canOpenFolder));
    entries.push_back(MakeSeparator());
    entries.push_back(MakeEntry(L"\u7f16\u8f91", L"F2", 103));

    // One entry: a dedicated picker handles 60+ categories without a submenu
    // taller than the screen.
    const int currentIndex = CurrentCategoryIndex();
    entries.push_back(MakeEntry(L"\u79fb\u52a8\u5230\u2026", L"", 105, categories.size() > 1));

    entries.push_back(MakeSeparator());
    // 从 Gyp 移除: the name says what actually happens to the original file.
    entries.push_back(MakeEntry(L"\u4ece Gyp \u79fb\u9664", L"Delete", 104, true, true));

    const std::wstring categoryId = category->id;
    const std::wstring itemId = item.id;

    ::SetForegroundWindow(window_);
    const UINT_PTR command =
        ui::ShowPopupMenu(window_, screenPt, theme_, scale_, DWrite(), std::move(entries));
    ::PostMessageW(window_, WM_NULL, 0, 0);

    switch (command) {
    case 100: {
        std::wstring error;
        const LaunchOutcome outcome = LaunchItem(item, paths::ItemLinkPath(item.id), false, &error);
        if (outcome == LaunchOutcome::Failed)
            dlg::Error(window_, L"Gyp", L"\u542f\u52a8\u5931\u8d25\uff1a\n" + error);
        else if (outcome == LaunchOutcome::Ok && model_.GetSettings().hideAfterLaunch)
            HideToTray();
        break;
    }
    case 101: {
        std::wstring error;
        const LaunchOutcome outcome = LaunchItem(item, paths::ItemLinkPath(item.id), true, &error);
        if (outcome == LaunchOutcome::Failed)
            dlg::Error(window_, L"Gyp", L"\u542f\u52a8\u5931\u8d25\uff1a\n" + error);
        break;
    }
    case 102:
        OpenContainingFolder(item.target);
        break;
    case 103: {
        if (!EnsureWritable()) break;
        const int current = CurrentCategoryIndex();
        for (int i = 0; i < static_cast<int>(category->items.size()); ++i) {
            if (category->items[static_cast<size_t>(i)].id == itemId) {
                (void)current;
                BeginRenameItem(i);
                break;
            }
        }
        break;
    }
    case 104:
        DeleteItemAt(index);
        break;
    case 105: {
        if (!EnsureWritable()) break;
        std::vector<std::wstring> names;
        names.reserve(categories.size());
        for (const Category& entry : categories) names.push_back(entry.name);
        const int chosen = ui::ShowCategoryPicker(window_, DWrite(), theme_, scale_, names,
                                                  currentIndex, screenPt);
        if (chosen >= 0 && chosen < static_cast<int>(categories.size()) &&
            categories[static_cast<size_t>(chosen)].id != categoryId) {
            model_.MoveItemToCategory(categoryId, itemId,
                                      categories[static_cast<size_t>(chosen)].id, -1);
            Repaint();
        }
        break;
    }
    default:
        if (command >= 200) {
            if (!EnsureWritable()) break;
            const int targetIndex = static_cast<int>(command) - 200;
            if (targetIndex >= 0 && targetIndex < static_cast<int>(categories.size())) {
                model_.MoveItemToCategory(categoryId, itemId, categories[static_cast<size_t>(targetIndex)].id, -1);
            }
        }
        break;
    }
}

void MainWindow::ShowGridMenu(POINT screenPt) {
    std::vector<ui::MenuEntry> entries;
    entries.push_back(MakeEntry(L"\u6dfb\u52a0\u6587\u4ef6", L"", 300));
    entries.push_back(MakeEntry(L"\u6dfb\u52a0\u6587\u4ef6\u5939", L"", 301));

    ::SetForegroundWindow(window_);
    const UINT_PTR command =
        ui::ShowPopupMenu(window_, screenPt, theme_, scale_, DWrite(), std::move(entries));
    ::PostMessageW(window_, WM_NULL, 0, 0);

    if (command == 300) AddItemsFromDialog(false);
    else if (command == 301) AddItemsFromDialog(true);
}

void MainWindow::ShowCategoryMenu(int index, POINT screenPt) {
    const auto& categories = model_.Categories();
    if (index < 0 || index >= static_cast<int>(categories.size())) return;

    std::vector<ui::MenuEntry> entries;
    entries.push_back(MakeEntry(L"\u7f16\u8f91\u6807\u7b7e", L"", 400));
    entries.push_back(MakeSeparator());
    entries.push_back(MakeEntry(L"\u5220\u9664", L"", 401, categories.size() > 1, true));

    ::SetForegroundWindow(window_);
    const UINT_PTR command =
        ui::ShowPopupMenu(window_, screenPt, theme_, scale_, DWrite(), std::move(entries));
    ::PostMessageW(window_, WM_NULL, 0, 0);

    if (command == 400) BeginRenameCategory(index);
    else if (command == 401) DeleteCategoryAt(index);
}

void MainWindow::ShowSidebarMenu(POINT screenPt) {
    std::vector<ui::MenuEntry> entries;
    entries.push_back(MakeEntry(L"\u65b0\u5efa\u5206\u7c7b", L"", 500));

    ::SetForegroundWindow(window_);
    const UINT_PTR command =
        ui::ShowPopupMenu(window_, screenPt, theme_, scale_, DWrite(), std::move(entries));
    ::PostMessageW(window_, WM_NULL, 0, 0);

    if (command == 500) AddCategory();
}

void MainWindow::ShowTitleMenu() {
    if (!window_) return;

    // Anchor the menu under the button so the pointer does not have to travel.
    RECT client{};
    ::GetClientRect(window_, &client);
    const float buttonWidth = kCaptionButtonWidth * scale_;
    POINT anchor{static_cast<LONG>(static_cast<float>(client.right) - 1.5f * buttonWidth),
                 static_cast<LONG>(kTitleHeight * scale_) - 2};
    ::ClientToScreen(window_, &anchor);

    std::vector<ui::MenuEntry> entries;
    entries.push_back(MakeEntry(L"\u8bbe\u7f6e", L"", 700));  // 设置
    entries.push_back(MakeEntry(L"\u5173\u4e8e", L"", 701));  // 关于

    const UINT_PTR choice =
        ui::ShowPopupMenu(window_, anchor, theme_, scale_, DWrite(), std::move(entries));
    if (choice == 700) {
        ShowSettings();
    } else if (choice == 701) {
        ShowAbout();
    }
}

namespace {

bool EnsureDirectory(const std::wstring& path) {
    if (::CreateDirectoryW(path.c_str(), nullptr)) return true;
    return ::GetLastError() == ERROR_ALREADY_EXISTS;
}

bool FileExists(const std::wstring& path) {
    const DWORD attributes = ::GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

// Runs a command hidden and waits for it, used only during the update hand-off.
bool RunHidden(const std::wstring& command) {
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION info{};
    std::wstring mutableCommand = command;
    if (!::CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, FALSE,
                          CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info)) {
        return false;
    }
    ::WaitForSingleObject(info.hProcess, 60000);
    ::CloseHandle(info.hThread);
    ::CloseHandle(info.hProcess);
    return true;
}

} // namespace

void MainWindow::ApplyDownloadedUpdate(const std::wstring& archive) {
    // Hand-off: unpack next to the running exe, then let a tiny script swap the
    // binary once this process has exited and relaunch it. The old binary is kept
    // as Gyp.exe.bak and restored if the swap fails, so a bad download cannot
    // leave the user without a working app.
    wchar_t selfPath[MAX_PATH]{};
    if (::GetModuleFileNameW(nullptr, selfPath, MAX_PATH) == 0) return;
    const std::wstring target(selfPath);

    wchar_t tempPath[MAX_PATH]{};
    if (::GetTempPathW(MAX_PATH, tempPath) == 0) return;
    const std::wstring work = std::wstring(tempPath) + L"gyp-update";
    const std::wstring unpacked = work + L"\\app";
    if (!EnsureDirectory(work) || !EnsureDirectory(unpacked)) return;

    // Windows 10+ ships bsdtar, which reads zip without extra dependencies.
    const std::wstring extract =
        L"tar.exe -xf \"" + archive + L"\" -C \"" + unpacked + L"\"";
    if (!RunHidden(extract)) return;

    const std::wstring staged = unpacked + L"\\Gyp.exe";
    if (!FileExists(staged)) return;

    const std::wstring scriptPath = work + L"\\apply.cmd";
    std::wstring script;
    script += L"@echo off\r\n";
    script += L":wait\r\n";
    script += L"tasklist /fi \"imagename eq Gyp.exe\" | find /i \"Gyp.exe\" >nul && "
              L"(timeout /t 1 /nobreak >nul & goto wait)\r\n";
    script += L"copy /y \"" + target + L"\" \"" + target + L".bak\" >nul\r\n";
    script += L"copy /y \"" + staged + L"\" \"" + target + L"\" >nul\r\n";
    script += L"if errorlevel 1 copy /y \"" + target + L".bak\" \"" + target + L"\" >nul\r\n";
    script += L"start \"\" \"" + target + L"\"\r\n";
    script += L"del \"%~f0\"\r\n";

    HANDLE file = ::CreateFileW(scriptPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    ::WriteFile(file, script.data(), static_cast<DWORD>(script.size() * sizeof(wchar_t)), &written,
                nullptr);
    ::CloseHandle(file);

    // Scripts need CRLF text; WriteFile above already wrote UTF-16, so rewrite as ANSI
    // through a second pass to keep cmd happy.
    {
        std::string ansi;
        const int need = ::WideCharToMultiByte(CP_ACP, 0, script.c_str(), -1, nullptr, 0, nullptr,
                                               nullptr);
        if (need > 1) {
            ansi.resize(static_cast<size_t>(need - 1));
            ::WideCharToMultiByte(CP_ACP, 0, script.c_str(), -1, ansi.data(), need, nullptr,
                                  nullptr);
        }
        HANDLE plain = ::CreateFileW(scriptPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                     FILE_ATTRIBUTE_NORMAL, nullptr);
        if (plain != INVALID_HANDLE_VALUE) {
            DWORD bytes = 0;
            ::WriteFile(plain, ansi.data(), static_cast<DWORD>(ansi.size()), &bytes, nullptr);
            ::CloseHandle(plain);
        }
    }

    ::ShellExecuteW(nullptr, L"open", scriptPath.c_str(), nullptr, work.c_str(), SW_HIDE);

    // WM_CLOSE would only hide to the tray, so leave for real: the script is
    // already waiting for this image to disappear.
    updateRelaunchStarted_ = true;
    SaveImmediately();
    exiting_ = true;
    if (window_) {
        ::DestroyWindow(window_);
        window_ = nullptr;
    }
    ::PostQuitMessage(0);
}
void MainWindow::ShowAbout() {
    if (!window_) return;
    // ASCII-only source: the Chinese text is written as Unicode escapes.
    std::wstring text;
    text += L"\u60a8\u597d\uff0c\u6b22\u8fce\u6765\u5230 Gyp\u3002\n\n";
    text += L"\u4e4b\u6240\u4ee5\u53eb\u505a Gyp\uff0c\u662f\u53d6\u81ea\u6ee1\u5929\u661f\u7684\u82f1\u6587\u7f29\u5199\uff0c\u5bd3\u610f\u662f\u201c\u5c0f\u800c\u7cbe\u7f8e\u201d\u3002\n\n";
    text += L"\u6211\u53eb\u505a\u4e5d\u5997\uff0c\u4e00\u540d\u666e\u901a\u7684\u5f00\u53d1\u7231\u597d\u8005\u3002\n\n";
    text += L"\u5982\u679c\u6709\u4efb\u4f55\u5efa\u8bae\uff0c\u53ef\u4ee5\u6dfb\u52a0\u6211\u7684\u4e2a\u4eba QQ\uff1a2919027108 \u8054\u7cfb\uff01";

    // Themed panel instead of a system dialog: no system sound, matches the theme.
    ui::ShowAboutBox(window_, DWrite(), theme_, scale_, text);
}

void MainWindow::ShowSettings() {
    ui::SettingsValues values;
    values.themeMode = model_.GetSettings().themeMode;
    values.hideAfterLaunch = model_.GetSettings().hideAfterLaunch;
    values.autoInstallUpdate = model_.GetSettings().autoInstallUpdate;
    values.autoStart = IsAutoStartEnabled();
    values.hotkey = model_.GetSettings().hotkey;
    values.hotkeyEnabled = model_.GetSettings().hotkeyEnabled;
    values.style = model_.GetSettings().style;
    values.opacity = model_.GetSettings().opacity;
    if (!ui::ShowSettingsPanel(window_, DWrite(), theme_, scale_, values)) {
        // Cancelled (or closed): put the previewed transparency back.
        ui::ApplyWindowOpacity(window_, model_.GetSettings().opacity);
        return;
    }

    bool changed = false;
    if (model_.GetSettings().opacity != values.opacity) {
        model_.GetSettings().opacity = values.opacity;
        ui::ApplyWindowOpacity(window_, values.opacity);
        changed = true;
    }
    if (model_.GetSettings().themeMode != values.themeMode ||
        model_.GetSettings().style != values.style) {
        model_.GetSettings().themeMode = values.themeMode;
        model_.GetSettings().style = values.style;
        ApplyTheme();
        UpdateLayout();
        changed = true;
    }
    if (model_.GetSettings().hideAfterLaunch != values.hideAfterLaunch) {
        model_.GetSettings().hideAfterLaunch = values.hideAfterLaunch;
        changed = true;
    }
    if (model_.GetSettings().autoInstallUpdate != values.autoInstallUpdate) {
        model_.GetSettings().autoInstallUpdate = values.autoInstallUpdate;
        changed = true;
    }
    if (model_.GetSettings().hotkey != values.hotkey ||
        model_.GetSettings().hotkeyEnabled != values.hotkeyEnabled) {
        model_.GetSettings().hotkey = values.hotkey;
        model_.GetSettings().hotkeyEnabled = values.hotkeyEnabled;
        const HotkeySpec spec = ParseHotkey(values.hotkey);
        model_.GetSettings().hotkeyMods = spec.valid ? static_cast<int>(spec.modifiers) : 0;
        model_.GetSettings().hotkeyVk = spec.valid ? static_cast<int>(spec.virtualKey) : 0;
        hotkeyWarned_ = false;
        UnregisterGlobalHotkey();
        RegisterGlobalHotkey();
        changed = true;
    }
    if (IsAutoStartEnabled() != values.autoStart) {
        if (!SetAutoStart(values.autoStart))
            dlg::Error(window_, L"Gyp", L"\u65e0\u6cd5\u4fee\u6539\u5f00\u673a\u81ea\u542f\u8bbe\u7f6e\u3002");
        else
            changed = true;
    }
    if (changed) SaveImmediately();

    // 检查更新 lives inside the settings panel; the panel itself is already closed.
    if (values.openUpdate) {
        ui::ShowUpdatePanel(window_, DWrite(), theme_, scale_,
                            [](const std::wstring& url, const std::wstring& name) {
                                platform::StartUpdateDownload(url, name);
                            });
        RequestAnimationFrame();
    }
}

void MainWindow::ToggleAutoStart() {
    const bool enabled = IsAutoStartEnabled();
    if (!SetAutoStart(!enabled)) {
        dlg::Error(window_, L"Gyp", L"\u65e0\u6cd5\u4fee\u6539\u5f00\u673a\u81ea\u542f\u8bbe\u7f6e\u3002");
    }
}

void MainWindow::ToggleHideAfterLaunch() {
    model_.GetSettings().hideAfterLaunch = !model_.GetSettings().hideAfterLaunch;
    SaveImmediately();
}

void MainWindow::ShowTrayMenu() {
    std::vector<ui::MenuEntry> entries;
    entries.push_back(MakeEntry(L"\u5f00\u673a\u81ea\u542f", L"", 601, true, false, IsAutoStartEnabled()));
    entries.push_back(MakeEntry(L"\u542f\u52a8\u540e\u81ea\u52a8\u9690\u85cf", L"", 602, true, false,
                                model_.GetSettings().hideAfterLaunch));
    entries.push_back(MakeSeparator());
    entries.push_back(MakeEntry(L"\u9000\u51fa", L"", 603));

    ::SetForegroundWindow(window_);
    POINT cursor{};
    ::GetCursorPos(&cursor);
    const UINT_PTR command =
        ui::ShowPopupMenu(window_, cursor, theme_, scale_, DWrite(), std::move(entries));
    ::PostMessageW(window_, WM_NULL, 0, 0);

    switch (command) {
    case 600: ShowFromTray(); break;
    case 601: ToggleAutoStart(); break;
    case 602: ToggleHideAfterLaunch(); break;
    case 603: ExitApplication(); break;
    default: break;
    }
}

// ---------------------------------------------------------------------------
// external drop
// ---------------------------------------------------------------------------

bool MainWindow::OnDropDragOver(POINT screenPt) {
    POINT clientPt = screenPt;
    ::ScreenToClient(window_, &clientPt);

    externalDrag_ = true;
    // A real drag sends DragOver every few dozen milliseconds. If that stops
    // without a DragLeave (source app closed, drop grabbed elsewhere), the
    // dashed frame would stay on screen for ever, so watch for silence.
    lastDropTick_ = ::GetTickCount64();
    if (!dropWatchTimer_) dropWatchTimer_ = ::SetTimer(window_, kDropWatchTimer, 250, nullptr);

    // One computation feeds the preview and the OLE drop effect: a sidebar row,
    // the grid, or nothing at all (title bar, sidebar footer, outside the window).
    bool overGrid = false;
    const int category = DropCategoryAt(clientPt, &overGrid);
    // A sidebar row and the grid are mutually exclusive.
    const int sidebarCategory = overGrid ? -1 : category;
    if (sidebarCategory != externalDropCategory_) {
        externalDropCategory_ = sidebarCategory;
        sidebar_.SetDropHighlight(sidebarCategory);
    }
    std::wstring targetName;
    if (overGrid) {
        if (const Category* current = CurrentCategory()) targetName = current->name;
    }
    grid_.SetExternalDropHover(overGrid, targetName);
    Repaint();
    return overGrid || sidebarCategory >= 0;
}

void MainWindow::OnDropLeave() {
    if (dropWatchTimer_) {
        ::KillTimer(window_, kDropWatchTimer);
        dropWatchTimer_ = 0;
    }
    if (!externalDrag_ && externalDropCategory_ < 0) return;
    externalDrag_ = false;
    externalDropCategory_ = -1;
    sidebar_.SetDropHighlight(-1);
    grid_.SetExternalDropHover(false, std::wstring());
    Repaint();
}

bool MainWindow::OnDropFiles(std::vector<std::wstring> paths, POINT screenPt) {
    POINT clientPt = screenPt;
    ::ScreenToClient(window_, &clientPt);

    bool overGrid = false;
    const int categoryIndex = DropCategoryAt(clientPt, &overGrid);

    OnDropLeave();
    if (paths.empty()) return false;
    if (categoryIndex < 0 || categoryIndex >= static_cast<int>(model_.Categories().size())) {
        return false;
    }
    if (!EnsureWritable()) return false;

    BeginAddFiles(std::move(paths), model_.Categories()[static_cast<size_t>(categoryIndex)].id);
    return true;
}

// ---------------------------------------------------------------------------
// window procedure
// ---------------------------------------------------------------------------

LRESULT CALLBACK MainWindow::WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = reinterpret_cast<MainWindow*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<MainWindow*>(create->lpCreateParams);
        ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) self->window_ = window;
    }
    if (!self) return ::DefWindowProcW(window, message, wParam, lParam);
    return self->HandleMessage(message, wParam, lParam);
}

LRESULT MainWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    if (debuglog::Enabled()) {
        debuglog::Message(message, wParam, lParam);
        if (message == WM_WINDOWPOSCHANGING) {
            const auto* pos = reinterpret_cast<WINDOWPOS*>(lParam);
            if (pos) {
                wchar_t b[256] = {};
                ::swprintf(b, 256, L"    pos x=%d y=%d cx=%d cy=%d flags=0x%X", pos->x, pos->y,
                           pos->cx, pos->cy, pos->flags);
                debuglog::Line(b);
            }
        } else if (message == WM_NCCALCSIZE && wParam) {
            const auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
            wchar_t b[256] = {};
            ::swprintf(b, 256, L"    nccalc rc=%ld,%ld,%ld,%ld", params->rgrc[0].left,
                       params->rgrc[0].top, params->rgrc[0].right, params->rgrc[0].bottom);
            debuglog::Line(b);
        } else if (message == WM_SIZE) {
            wchar_t b[256] = {};
            ::swprintf(b, 256, L"    size=%dx%d", LOWORD(lParam), HIWORD(lParam));
            debuglog::Line(b);
        } else if (message == WM_WINDOWPOSCHANGED) {
            RECT rc{};
            ::GetWindowRect(window_, &rc);
            wchar_t b[256] = {};
            ::swprintf(b, 256, L"    now rect=%ld,%ld,%ld,%ld", rc.left, rc.top, rc.right, rc.bottom);
            debuglog::Line(b);
        }
    }
    if (showExistingMessage_ != 0 && message == showExistingMessage_) {
        ShowFromTray();
        return 0;
    }
    if (taskbarCreatedMessage_ != 0 && message == taskbarCreatedMessage_) {
        // Explorer restarted: put the notification icon back.
        tray_.Add(window_, kMsgTray, appIconSmall_, L"Gyp");
        return 0;
    }

    switch (message) {
    case WM_CREATE: {
        BOOL dark = theme_.dark ? TRUE : FALSE;
        ::DwmSetWindowAttribute(window_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        DWORD corner = 2;  // DWMWCP_ROUND
        ::DwmSetWindowAttribute(window_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        return 0;
    }
    case WM_NCCALCSIZE: {
        // Keep the standard frame (shadow, snapping, Win11 rounding) but let the
        // client area cover the whole window, so the caption is never drawn (7.4).
        if (wParam) {
            auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
            if (::IsZoomed(window_)) {
                const int frameX = ::GetSystemMetrics(SM_CXSIZEFRAME) + ::GetSystemMetrics(SM_CXPADDEDBORDER);
                const int frameY = ::GetSystemMetrics(SM_CYSIZEFRAME) + ::GetSystemMetrics(SM_CXPADDEDBORDER);
                params->rgrc[0].left += frameX;
                params->rgrc[0].right -= frameX;
                params->rgrc[0].top += frameY;
                params->rgrc[0].bottom -= frameY;
            }
            return 0;
        }
        // The wParam == FALSE form asks about the proposed client rectangle.
        auto* clientRect = reinterpret_cast<RECT*>(lParam);
        RECT windowRect{};
        if (clientRect && ::GetWindowRect(window_, &windowRect)) *clientRect = windowRect;
        return 0;
    }
    case WM_NCACTIVATE:
        return TRUE;
    case WM_NCHITTEST: {
        if (::IsZoomed(window_)) break;
        POINT screenPt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        POINT clientPt = screenPt;
        ::ScreenToClient(window_, &clientPt);
        RECT client{};
        ::GetClientRect(window_, &client);
        const int border = ::MulDiv(6, static_cast<int>(dpi_), 96);
        const bool left = clientPt.x < border;
        const bool right = clientPt.x >= client.right - border;
        const bool top = clientPt.y < border;
        const bool bottom = clientPt.y >= client.bottom - border;
        if (top && left) return HTTOPLEFT;
        if (top && right) return HTTOPRIGHT;
        if (bottom && left) return HTBOTTOMLEFT;
        if (bottom && right) return HTBOTTOMRIGHT;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
        if (top) return HTTOP;
        if (bottom) return HTBOTTOM;

        if (static_cast<float>(clientPt.y) < kTitleHeight * scale_) {
            if (HitTitleButton(clientPt) == 0) return HTCAPTION;
            return HTCLIENT;
        }
        return HTCLIENT;
    }
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
        info->ptMinTrackSize.x = static_cast<LONG>(kMinWidth * scale_);
        info->ptMinTrackSize.y = static_cast<LONG>(kMinHeight * scale_);
        return 0;
    }
    case WM_CAPTURECHANGED:
        // Capture went to somebody else (Alt+Tab, a popup, the shell): finish every
        // in-flight press/drag so no floating card, placeholder, sidebar highlight
        // or pressed state survives. Normal mouse-up paths clear their own state
        // before calling ReleaseCapture, so they arrive here with nothing to do.
        if (reinterpret_cast<HWND>(lParam) != window_) {
            resizingSidebar_ = false;
            titleButtonPressed_ = 0;
            sidebar_.CancelDrag();
            grid_.CancelDrag();
            ClearItemDropHighlight();
            Repaint();
        }
        return 0;
    case WM_SETCURSOR: {
        if (LOWORD(lParam) == HTCLIENT && window_) {
            POINT pt{};
            ::GetCursorPos(&pt);
            ::ScreenToClient(window_, &pt);
            if (SidebarEdgeHit(pt) || resizingSidebar_) {
                ::SetCursor(::LoadCursorW(nullptr, IDC_SIZEWE));
                return TRUE;
            }
        }
        break;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        ::BeginPaint(window_, &paint);
        Paint();
        ::EndPaint(window_, &paint);
        return 0;
    }
    case WM_SIZE:
        UpdateLayout();
        // Persist the size as it changes so the next launch opens the same way.
        // A maximised/minimised window reports the full screen (or a zero rect),
        // so only the normal state is remembered.
        if (!::IsZoomed(window_) && !::IsIconic(window_)) {
            RECT frame{};
            if (::GetWindowRect(window_, &frame)) {
                model_.GetSettings().winX = frame.left;
                model_.GetSettings().winY = frame.top;
                model_.GetSettings().winW = std::max<LONG>(1, frame.right - frame.left);
                model_.GetSettings().winH = std::max<LONG>(1, frame.bottom - frame.top);
                ScheduleSave();
            }
        }
        Repaint();
        return 0;
    case WM_EXITSIZEMOVE: {
        RECT rect{};
        if (::GetWindowRect(window_, &rect)) {
            model_.GetSettings().winX = rect.left;
            model_.GetSettings().winY = rect.top;
            model_.GetSettings().winW = std::max<LONG>(1, rect.right - rect.left);
            model_.GetSettings().winH = std::max<LONG>(1, rect.bottom - rect.top);
            ScheduleSave();
        }
        return 0;
    }
    case WM_DPICHANGED: {
        dpi_ = HIWORD(wParam);
        scale_ = static_cast<float>(dpi_) / 96.0f;
        iconPx_ = IconLoader::BucketForScale(scale_);
        fonts_.Create(dwriteFactory_.Get(), scale_);
        const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
        ::SetWindowPos(window_, nullptr, suggested->left, suggested->top,
                       suggested->right - suggested->left, suggested->bottom - suggested->top,
                       SWP_NOZORDER | SWP_NOACTIVATE);
        grid_.OnScaleChanged();
        UpdateLayout();
        Repaint();
        return 0;
    }
    case WM_SETTINGCHANGE:
        if (lParam && ::wcscmp(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) {
            ApplyTheme();
        }
        return 0;
    case WM_MOUSEMOVE:
        OnMouseMove(POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
        if (!trackingMouse_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            ::TrackMouseEvent(&track);
            trackingMouse_ = true;
        }
        return 0;
    case WM_MOUSELEAVE:
        trackingMouse_ = false;
        OnMouseLeave();
        return 0;
    case WM_LBUTTONDOWN:
        OnLeftButtonDown(POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
        return 0;
    case WM_LBUTTONUP:
        OnLeftButtonUp(POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
        return 0;
    case WM_RBUTTONDOWN: {
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (static_cast<float>(pt.x) < SidebarWidth() &&
            static_cast<float>(pt.y) >= kTitleHeight * scale_) {
            sidebar_.OnRightButtonDown(pt);
            return 0;
        }
        grid_.OnRightButtonDown(pt, CurrentItems());
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ::ScreenToClient(window_, &pt);
        OnMouseWheel(pt, GET_WHEEL_DELTA_WPARAM(wParam));
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) {
            // Alt+Tab during a press or drag would otherwise leave the mouse-up
            // unhandled and the next click would be read as the tail of that drag.
            sidebar_.CancelDrag();
            grid_.CancelDrag();
            ClearItemDropHighlight();
        } else {
            // Coming back to Gyp raises any edit panel that was left open.
            ui::BringEditPanelToFront();
        }
        return 0;
    case WM_KEYDOWN:
        OnKeyDown(wParam, (::GetKeyState(VK_CONTROL) & 0x8000) != 0,
                  (::GetKeyState(VK_SHIFT) & 0x8000) != 0);
        return 0;
    case WM_TIMER:
        if (wParam == kAnimationTimer) {
            TickAnimation();
            return 0;
        }
        if (wParam == kSaveDebounceTimer) {
            ::KillTimer(window_, kSaveDebounceTimer);
            saveDebounceTimer_ = 0;
            if (saveDirty_) {
                saveDirty_ = false;
                store_.RequestSave(Store::Serialize(model_));
            }
            return 0;
        }
        if (wParam == kSaveWatchTimer) {
            ReportSaveResult();
            return 0;
        }
        if (wParam == kDropWatchTimer) {
            if (externalDrag_ && ::GetTickCount64() - lastDropTick_ > 700) {
                // The drag ended without telling us.
                OnDropLeave();
            }
            return 0;
        }
        if (wParam == kUndoTimer) {
            if (undoVisible_ && ::GetTickCount64() >= undoExpiresAt_) CommitUndo();
            return 0;
        }
        break;
    case WM_HOTKEY:
        if (wParam == 1) {
            ToggleFromTray();
            return 0;
        }
        break;
    case kMsgTray: {
        const UINT event = LOWORD(lParam);
        if (event == WM_LBUTTONUP || event == NIN_SELECT || event == NIN_KEYSELECT) {
            // A single left click always brings the window up (never hides it).
            ShowFromTray();
        } else if (event == WM_RBUTTONUP || event == WM_CONTEXTMENU) {
            ShowTrayMenu();
        }
        return 0;
    }
    case kMsgIconReady:
        Repaint();
        return 0;
    case kMsgAddReady:
        CommitAddedItems(reinterpret_cast<AddResult*>(lParam));
        return 0;
    case WM_CLOSE:
        if (!exiting_) {
            HideToTray();
            return 0;
        }
        break;
    case WM_ENDSESSION:
        if (wParam) SaveOnExit();
        return 0;
    case WM_DESTROY: {
        aliveFlag_->store(false);
        StopAnimationTimer();
        UnregisterGlobalHotkey();
        iconLoader_.Stop();
        ::RevokeDragDrop(window_);
        dropTarget_.Reset();
        tray_.Remove();
        SaveOnExit();
        store_.Shutdown();
        ::PostQuitMessage(0);
        return 0;
    }
    default:
        break;
    }
    return ::DefWindowProcW(window_, message, wParam, lParam);
}

} // namespace tb
