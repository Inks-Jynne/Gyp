#pragma once
#include <windows.h>
#include <d2d1.h>
#include <wrl/client.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/Types.h"

namespace tb {

class MainWindow;
struct TextFormats;

// Icon grid. Self-drawn view; owns hit testing, scrolling, drag reordering and
// the per-cell animations (4.3).
class Grid {
public:
    void Attach(MainWindow* owner) { owner_ = owner; }

    void SetLayoutRect(const D2D1_RECT_F& rect);
    void OnModelChanged(const std::vector<Item>& items);
    // Warm the icon cache in the background so the first visit to a category does
    // not pay the decode cost inside one frame.
    void QueueIconWarmup(const std::vector<Item>& items);
    void SnapToLayout(const std::vector<Item>& items);
    void OnCategoryChanged();
    // Seeds the category id at startup so the first switch away remembers the
    // initial category's scroll position.
    void SyncCategoryId();
    // Seeds / applies the shortcut icon tier (small 32, standard 48, large 64
    // DIP). The confirmed tier lives in Settings; Grid keeps the tier its
    // current layout was built with so a change can re-anchor by item id.
    void SyncShortcutIconTier();
    void OnShortcutIconTierChanged(const std::vector<Item>& items);
    void OnScaleChanged();

    void Paint(ID2D1RenderTarget* target, const TextFormats& fonts, const std::vector<Item>& items);
    bool Animate(float dtSeconds, const std::vector<Item>& items);
    void AdvanceSwitchFade();

    void OnMouseMove(POINT clientPt, const std::vector<Item>& items);
    void OnMouseLeave();
    bool OnLeftButtonDown(POINT clientPt, const std::vector<Item>& items);
    bool OnLeftButtonUp(POINT clientPt, const std::vector<Item>& items);
    bool OnRightButtonDown(POINT clientPt, const std::vector<Item>& items);
    bool OnMouseWheel(POINT clientPt, int delta, const std::vector<Item>& items);
    bool OnKeyDown(WPARAM key, bool ctrl, bool shift, const std::vector<Item>& items);
    void CancelDrag();

    bool IsDragging() const { return dragging_; }
    // External file drag: a borderless rounded receive zone plus a hint pill.
    void SetExternalDropHover(bool hover, const std::wstring& categoryName);
    void FlashItem(const std::wstring& itemId);
    // Drops the D2D bitmap for one item so the next paint asks for fresh pixels.
    void InvalidateIcon(const std::wstring& itemId);
    void EnsureSelectionVisible(const std::vector<Item>& items);
    int SelectedIndex() const { return selected_; }
    void SetSelectedIndex(int index) { selected_ = index; }
    int HoveredIndex() const { return hover_; }
    D2D1_RECT_F Rect() const { return rect_; }
    RECT NameRect(int index, const std::vector<Item>& items) const;

private:
    struct Metrics {
        float cellW = 96.0f;
        float cellH = 96.0f;
        float gap = 4.0f;
        float pad = 12.0f;
        float iconSize = 48.0f;
        int columns = 1;
        float originX = 0.0f;
        float originY = 0.0f;
    };

    Metrics ComputeMetrics() const;
    Metrics ComputeMetricsFor(ShortcutIconSize tier) const;
    D2D1_POINT_2F SlotTopLeft(int slot, const Metrics& metrics) const;
    int HitTestIndex(POINT clientPt, const std::vector<Item>& items) const;
    int SlotIndexAt(POINT clientPt, const std::vector<Item>& items) const;
    int ComputeInsertIndex(POINT clientPt, const std::vector<Item>& items) const;
    int DisplaySlot(int modelIndex) const;
    void UpdateScrollBounds(const std::vector<Item>& items, const Metrics& metrics);
    bool IsMissingItem(const Item& item);
    ID2D1Bitmap* IconBitmapFor(const Item& item, ID2D1RenderTarget* target, bool priority = false);
    ID2D1SolidColorBrush* CachedBrush(ID2D1RenderTarget* target, const D2D1_COLOR_F& color);
    void ClearBrushCache();
    void DrawCell(ID2D1RenderTarget* target, const TextFormats& fonts, const Item& item,
                  const D2D1_RECT_F& cell, float contentAlpha, float hoverAlpha, bool selected,
                  float flash, bool pressed = false);
    void DrawEmptyState(ID2D1RenderTarget* target, const TextFormats& fonts);
    D2D1_RECT_F EmptyAddButtonRect() const;
    void DrawScrollbar(ID2D1RenderTarget* target, const Metrics& metrics, int itemCount);
    bool ScrollbarThumb(const Metrics& metrics, int itemCount, D2D1_RECT_F& track,
                        D2D1_RECT_F& thumb) const;

    MainWindow* owner_ = nullptr;
    D2D1_RECT_F rect_{};

    float scroll_ = 0.0f;
    float scrollTarget_ = 0.0f;
    float scrollMax_ = 0.0f;
    bool hoverInside_ = false;
    ShortcutIconSize iconSizeTier_ = kDefaultShortcutIconSize;

    int hover_ = -1;
    D2D1_POINT_2F hoverPoint_{0.0f, 0.0f};  // pointer position inside the hovered cell
    int pressed_ = -1;
    int selected_ = -1;
    int dragIndex_ = -1;
    int insertIndex_ = 0;
    bool dragging_ = false;
    // Category switch: the new content fades and rises into place (clock-driven).
    std::vector<Item> warmQueue_;                   // icons decoded a few per frame
    std::wstring categoryId_;                       // category currently shown
    std::unordered_map<std::wstring, float> scrollMemory_;  // scroll per category
    float switchAlpha_ = 1.0f;
    ULONGLONG switchTick_ = 0;
    bool switchFading_ = false;
    bool switchQuick_ = false;   // a second switch reuses a shorter fade

    bool settling_ = false;          // visual hand-off after the release
    ULONGLONG settleTick_ = 0;       // start of the settle animation
    std::wstring settleItemId_;      // item that is still flying into its slot
    int settleSlot_ = 0;             // the slot it now occupies
    D2D1_POINT_2F settleFrom_{};     // where the card was at release
    bool pressing_ = false;
    POINT pressPoint_{};
    D2D1_POINT_2F dragOrigin_{};
    D2D1_POINT_2F dragOffset_{};

    bool externalHover_ = false;
    float dropAlpha_ = 0.0f;          // 0 hidden, 1 fully faded in
    ULONGLONG dropShownAt_ = 0;       // when the zone started fading in
    ULONGLONG dropHiddenAt_ = 0;      // when it started fading out
    std::wstring dropCategoryName_;   // shown in the hint pill
    bool scrollbarHover_ = false;
    bool scrollbarDragging_ = false;
    float scrollbarGrab_ = 0.0f;

    // A removed cell fades out where it was, while the rest slide into the gap.
    struct Ghost {
        Item item;
        float x = 0.0f;
        float y = 0.0f;
        float alpha = 1.0f;
    };

    std::unordered_map<std::wstring, D2D1_POINT_2F> cellPos_;
    std::unordered_map<std::wstring, Item> knownItems_;
    std::vector<Ghost> ghosts_;
    std::unordered_map<std::wstring, float> hoverAlpha_;
    std::unordered_map<std::wstring, float> flash_;
    std::unordered_map<std::wstring, Microsoft::WRL::ComPtr<ID2D1Bitmap>> iconBitmaps_;
    std::unordered_map<unsigned int, Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>> brushes_;
    ID2D1RenderTarget* brushTarget_ = nullptr;
    std::unordered_map<std::wstring, bool> missingCache_;

};

} // namespace tb
