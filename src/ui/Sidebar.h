#pragma once
#include <windows.h>
#include <d2d1.h>

#include <string>
#include <unordered_map>

#include <wrl/client.h>

namespace tb {

class MainWindow;
struct TextFormats;

// Category list. A self-drawn view, not a child window (5.2).
class Sidebar {
public:
    static constexpr int kHitNone = -1;
    static constexpr int kHitPlus = -2;

    void Attach(MainWindow* owner) { owner_ = owner; }
    void SetLayoutRect(const D2D1_RECT_F& rect);
    void OnModelChanged();
    void SnapToLayout();
    void RepaintRequested();

    void Paint(ID2D1RenderTarget* target, const TextFormats& fonts);
    bool Animate(float dtSeconds);

    void OnMouseMove(POINT clientPt);
    void OnMouseLeave();
    bool OnLeftButtonDown(POINT clientPt);
    bool OnLeftButtonUp(POINT clientPt);
    bool OnRightButtonDown(POINT clientPt);
    bool OnMouseWheel(POINT clientPt, int delta);
    bool IsDragging() const { return dragging_; }
    bool IsSettling() const { return dragSettling_; }
    void CancelDrag();

    int HitTest(POINT clientPt) const;
    void SetDropHighlight(int index);
    void EnsureIndexVisible(int index);
    RECT RowRect(int index) const;

private:
    float Scale() const;
    float RowHeight() const;
    float ScrollAreaTop() const;
    float ScrollAreaHeight() const;
    float PlusTop() const;
    void ClampScroll();
    float RowTop(int index) const;
    int InsertIndexFor(float y) const;

    MainWindow* owner_ = nullptr;
    D2D1_RECT_F rect_{};

    float scroll_ = 0.0f;
    float scrollTarget_ = 0.0f;
    float selTravel_ = 0.0f;        // 0 settled, 1 mid-flight
    float selDirection_ = 1.0f;     // +1 travelling down, -1 travelling up
    float scrollbarAlpha_ = 0.0f;   // 0 hidden, 1 fully visible
    ULONGLONG lastScrollTick_ = 0;  // keeps the bar up briefly after scrolling
    int hoverIndex_ = kHitNone;
    int pressedIndex_ = kHitNone;
    int dragIndex_ = kHitNone;
    std::wstring dragCategoryId_;   // identity of the row being moved
    int insertIndex_ = 0;
    bool dragging_ = false;
    bool pressing_ = false;
    POINT pressPoint_{};
    // The row being dragged is painted on top of the list, following the pointer.
    POINT dragPoint_{};
    float dragGrabOffset_ = 0.0f;  // where inside the row the press happened
    float dragY_ = 0.0f;           // top of the floating row, in client coords
    float dragTargetY_ = 0.0f;     // where the pointer wants it to be
    float dragSettleFromY_ = 0.0f; // where the landing animation starts
    float dragShadow_ = 1.0f;      // shadow strength, fades on release
    bool dragSettling_ = false;    // sliding into the gap after the release
    int dragSettleTarget_ = 0;
    ULONGLONG settleTick_ = 0;     // start of the landing animation
    float autoScroll_ = 0.0f;      // -1 up, +1 down while dragging near an edge
    int dropHighlight_ = kHitNone;
    bool hoverInside_ = false;
    bool hoverPlus_ = false;

    // Animated selection pill: slides between rows and stretches while moving.
    float selY_ = -1.0f;
    float selStretch_ = 0.0f;
    // The little accent bar eases after the capsule without overshooting: it
    // elongates while it travels and pulses in size, then settles cleanly.
    bool AnimateAccentBar();
    float accentY_ = -1.0f;           // centre y in client coords
    float accentStretch_ = 0.0f;      // extra height in DIP-scaled px while moving
    float accentScale_ = 1.0f;        // uniform scale of the droplet (rest = 1)
    ULONGLONG lastAccentTick_ = 0;
    // Clock-driven tween state: independent of the animation timer, so a rapid
    // switch can never leave the pill stranded between two rows.
    // Brush cache: D2D resource creation every frame was the source of the
    // intermittent 60-110 ms hitches in the jelly theme.
    std::unordered_map<unsigned long long, Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>> brushCache_;
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> jellyStops_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> jellyBody_;
    float selFrom_ = -1.0f;
    float selTo_ = -1.0f;
    ULONGLONG selStart_ = 0;
    ULONGLONG lastPillTick_ = 0;   // guards against two advances per frame
    void UpdatePill();
    ID2D1SolidColorBrush* CachedBrush(ID2D1RenderTarget* target, const D2D1_COLOR_F& colour);

    std::unordered_map<std::wstring, float> rowShift_;
};

} // namespace tb
