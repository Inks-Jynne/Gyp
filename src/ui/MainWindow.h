#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "core/Model.h"
#include "core/Store.h"
#include "platform/DropTarget.h"
#include "platform/IconLoader.h"
#include "ui/Grid.h"
#include "ui/BrandMark.h"
#include "ui/EditDialogs.h"
#include "ui/Sidebar.h"
#include "ui/TextFormats.h"
#include "ui/Theme.h"
#include "ui/TrayIcon.h"

namespace tb {

class MainWindow final : public DropHost {
public:
    static constexpr UINT kMsgIconReady = WM_APP + 1;
    static constexpr UINT kMsgTray = WM_APP + 2;
    static constexpr UINT kMsgAddReady = WM_APP + 3;

    static const wchar_t* ClassName() { return L"Gyp.MainWindow"; }

    MainWindow();
    ~MainWindow() override;

    bool Create(HINSTANCE instance, bool silent);
    HWND Handle() const { return window_; }

    // ---- services used by the views -------------------------------------
    const Theme& GetTheme() const { return theme_; }
    bool AnimationsEnabled() const { return animationsEnabled_; }
    // True while the animation timer is running; used to react to rapid input.
    bool FrameScheduled() const { return animationTimer_ != 0; }
    IDWriteFactory* DWrite() const { return dwriteFactory_.Get(); }
    float Scale() const { return scale_; }
    int IconSize() const { return iconPx_; }        // cache bucket in pixels
    float DisplayIconSize() const {
        return ShortcutIconMetricsFor(model_.GetSettings().shortcutIconSize).iconDip * scale_;
    }
    // The confirmed tier; Grid asks for it so every layout path reads one value.
    ShortcutIconSize ShortcutIconTier() const { return model_.GetSettings().shortcutIconSize; }
    ID2D1Factory* D2DFactory() const { return d2dFactory_.Get(); }
    IconLoader& Icons() { return iconLoader_; }
    Model& GetModel() { return model_; }
    const std::vector<Category>& Categories() const { return model_.Categories(); }
    int CurrentCategoryIndex() const;
    const Category* CurrentCategory() const;
    const std::vector<Item>& CurrentItems() const;
    int SidebarHitTest(POINT clientPt) const { return sidebar_.HitTest(clientPt); }

    // ---- actions the views trigger --------------------------------------
    void SelectCategory(int index);
    void SelectCategoryById(const std::wstring& id);
    void Repaint();
    void BeginRenameCategory(int index);
    void BeginRenameItem(int index);
    void LaunchItemAt(int index);
    void ShowCategoryMenu(int index, POINT screenPt);
    void ShowSidebarMenu(POINT screenPt);
    void ShowItemMenu(int index, POINT screenPt);
    void ShowGridMenu(POINT screenPt);
    void MoveCategoryTo(int from, int to);
    void MoveItemWithinCurrent(int from, int to);
    void DropItemOnCategory(int itemIndex, int categoryIndex);
    void NotifyItemDragMove(POINT clientPt);
    void ClearItemDropHighlight();
    void RequestAnimationFrame();
    void AddCategory();
    void DeleteItemAt(int index);
    void UndoRemove();
    void CommitUndo();
    void PaintUndoBar(ID2D1RenderTarget* target);
    void PaintSaveChip(ID2D1RenderTarget* target);
    D2D1_RECT_F SaveChipRect() const;
    bool HitSaveChip(POINT clientPt) const;
    D2D1_RECT_F UndoBarRect() const;
    D2D1_RECT_F UndoButtonRect() const;
    bool HitUndoButton(POINT clientPt) const;
    std::wstring UndoMessage(float maxWidth);
    void DeleteCategoryAt(int index);

    // ---- DropHost -------------------------------------------------------
    bool OnDropDragOver(POINT screenPt) override;
    void OnDropLeave() override;
    bool OnDropFiles(std::vector<std::wstring> paths, POINT screenPt) override;

    // ---- shell behaviour ------------------------------------------------
    void ShowFromTray();
    void ToggleFromTray();
    void HideToTray();
    void ExitApplication();

private:
    struct AddResult {
        std::vector<Item> items;
        std::wstring categoryId;
        int skipped = 0;
    };

    static LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    // setup
    bool RegisterWindowClass();
    void LoadData();
    RECT InitialWindowRect() const;
    void ApplyTheme();
    void UpdateTrayIcon(bool force);
    void UpdateIconBucket();
    void RegisterGlobalHotkey();
    void UnregisterGlobalHotkey();

    // rendering
    bool EnsureDeviceResources();
    void DiscardDeviceResources();
    void UpdateLayout();
    void Paint();
    void PaintTitleBar(ID2D1RenderTarget* target);
    void PaintGlassBackdrop(ID2D1RenderTarget* target);

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> Brush(const D2D1_COLOR_F& color);

    // input
    void OnLeftButtonDown(POINT clientPt);
    void OnLeftButtonUp(POINT clientPt);
    void OnMouseMove(POINT clientPt);
    void OnMouseLeave();
    void OnKeyDown(WPARAM key, bool ctrl, bool shift);
    void OnMouseWheel(POINT clientPt, int delta);
    int HitTitleButton(POINT clientPt) const;  // 0 none, 1 minimize, 2 close

    // actions
    void ScheduleSave();
    void ReportSaveResult();
    void SaveImmediately();
    bool SaveOnExit();
    void RetryFailedSave();
    bool EnsureWritable();
    int DropCategoryAt(POINT clientPt, bool* overGrid) const;
    void OnModelChanged();
    void AddItemsFromDialog(bool folders);
    void BeginAddFiles(std::vector<std::wstring> paths, const std::wstring& categoryId);
    void CommitAddedItems(AddResult* result);
    void RemoveItemArtifacts(const Item& item);
    bool ItemIsMissing(const Item& item) const;
    void ShowTrayMenu();
    void ShowSettings();
    void ShowTitleMenu();
    void ShowAbout();
    void ApplyDownloadedUpdate(const std::wstring& archive);
    void ToggleAutoStart();
    void ToggleHideAfterLaunch();
    void EnsureSelectionVisible();

    // animation
    void TickAnimation();
    void EnsureAnimationTimer();
    void StopAnimationTimer();

    HINSTANCE instance_ = nullptr;
    HWND window_ = nullptr;
    bool silent_ = false;
    bool exiting_ = false;
    bool hotkeyRegistered_ = false;
    bool hotkeyWarned_ = false;
    UINT showExistingMessage_ = 0;
    UINT taskbarCreatedMessage_ = 0;

    Model model_;
    Store store_;
    Theme theme_;
    TextFormats fonts_;
    ui::BrandMark brandMark_;   // layered-glass mark, drawn in the title bar
    Sidebar sidebar_;
    Grid grid_;
    IconLoader iconLoader_;
    TrayIcon tray_;

    Microsoft::WRL::ComPtr<DropTarget> dropTarget_;

    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> renderTarget_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;

    float scale_ = 1.0f;
    UINT dpi_ = 96;
    int iconPx_ = 48;
    HICON appIconSmall_ = nullptr;
    HICON appIconLarge_ = nullptr;


    int titleButtonHover_ = 0;
    int titleButtonPressed_ = 0;
    bool trackingMouse_ = false;
    UINT_PTR animationTimer_ = 0;
    ULONGLONG lastAnimationTick_ = 0;

    float SidebarWidth() const;
    bool SidebarEdgeHit(POINT clientPt) const;

    bool animationsEnabled_ = true;
    static constexpr UINT_PTR kUndoTimer = 7;
    static constexpr ULONGLONG kUndoWindowMs = 3000;  // 移除提示停留 3 秒
    UINT_PTR undoTimer_ = 0;
    bool undoVisible_ = false;
    bool undoHover_ = false;
    bool undoFocused_ = false;
    Item undoItem_{};
    std::wstring undoCategoryId_;
    std::wstring undoName_;
    std::wstring undoSavedLink_;
    int undoIndex_ = -1;
    ULONGLONG undoExpiresAt_ = 0;
    UINT_PTR saveWatchTimer_ = 0;
    bool saveWarned_ = false;
    bool saveFailed_ = false;
    bool saveChipHover_ = false;
    bool exitFlushed_ = false;
    bool resizingSidebar_ = false;
    int resizeStartX_ = 0;
    float resizeStartWidth_ = 0.0f;

    bool externalDrag_ = false;
    int externalDropCategory_ = -1;
    UINT_PTR dropWatchTimer_ = 0;
    UINT_PTR saveDebounceTimer_ = 0;
    bool saveDirty_ = false;
    bool frameRequested_ = false;  // set by RequestAnimationFrame during a tick
    bool iconsWarmed_ = false;             // icon cache prefilled after startup
    bool updateRelaunchStarted_ = false;   // handing over to the update script
    ULONGLONG updateFinishedAt_ = 0;       // when the download completed
    ULONGLONG lastDropTick_ = 0;

    std::shared_ptr<std::atomic<bool>> aliveFlag_ = std::make_shared<std::atomic<bool>>(true);
};

} // namespace tb
