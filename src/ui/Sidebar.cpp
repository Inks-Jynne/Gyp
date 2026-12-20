#include "Sidebar.h"

#include "MainWindow.h"

#include <algorithm>
#include <cmath>

namespace tb {
namespace {

constexpr float kRowHeight = 36.0f;
constexpr float kSidePadding = 8.0f;
// One duration for the landing card and for the rows that follow it.
constexpr float kSettleSeconds = 0.16f;
constexpr float kTopPadding = 8.0f;
constexpr float kRadius = 6.0f;
constexpr float kPlusHeight = 36.0f;

unsigned long long ColourKey(const D2D1_COLOR_F& c) {
    const unsigned r = static_cast<unsigned>(std::lround(std::clamp(c.r, 0.0f, 1.0f) * 255.0f));
    const unsigned g = static_cast<unsigned>(std::lround(std::clamp(c.g, 0.0f, 1.0f) * 255.0f));
    const unsigned b = static_cast<unsigned>(std::lround(std::clamp(c.b, 0.0f, 1.0f) * 255.0f));
    const unsigned a = static_cast<unsigned>(std::lround(std::clamp(c.a, 0.0f, 1.0f) * 255.0f));
    return (static_cast<unsigned long long>(a) << 24) | (r << 16) | (g << 8) | b;
}

Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> MakeBrush(ID2D1RenderTarget* target,
                                                       const D2D1_COLOR_F& color) {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (target) target->CreateSolidColorBrush(color, &brush);
    return brush;
}

float Ease(float value, float target, float dt, float tau = 0.045f) {
    if (std::fabs(target - value) < 0.4f) return target;
    const float k = 1.0f - std::exp(-dt / tau);
    return value + (target - value) * k;
}

} // namespace

float Sidebar::Scale() const { return owner_ ? owner_->Scale() : 1.0f; }
float Sidebar::RowHeight() const { return kRowHeight * Scale(); }
float Sidebar::ScrollAreaTop() const { return rect_.top + kTopPadding * Scale(); }
float Sidebar::PlusTop() const { return rect_.bottom - (kPlusHeight + 4.0f) * Scale(); }
float Sidebar::ScrollAreaHeight() const {
    return std::max(0.0f, PlusTop() - ScrollAreaTop());
}

float Sidebar::RowTop(int index) const {
    return ScrollAreaTop() + static_cast<float>(index) * RowHeight() - scroll_;
}

RECT Sidebar::RowRect(int index) const {
    const float pad = kSidePadding * Scale();
    RECT row{};
    row.left = static_cast<LONG>(rect_.left + pad);
    row.right = static_cast<LONG>(rect_.right - pad);
    row.top = static_cast<LONG>(RowTop(index));
    row.bottom = static_cast<LONG>(RowTop(index) + RowHeight());
    return row;
}

void Sidebar::SetLayoutRect(const D2D1_RECT_F& rect) {
    rect_ = rect;
    ClampScroll();
}

void Sidebar::ClampScroll() {
    const int count = owner_ ? static_cast<int>(owner_->Categories().size()) : 0;
    const float contentHeight = static_cast<float>(count) * RowHeight();
    const float maximum = std::max(0.0f, contentHeight - ScrollAreaHeight());
    scroll_ = std::clamp(scroll_, 0.0f, maximum);
    scrollTarget_ = std::clamp(scrollTarget_, 0.0f, maximum);
}

void Sidebar::SnapToLayout() {
    scroll_ = scrollTarget_;
    selStretch_ = 0.0f;
    accentY_ = -1.0f;
    accentStretch_ = 0.0f;
    accentScale_ = 1.0f;
    lastAccentTick_ = 0;
    rowShift_.clear();
    if (owner_) {
        const int current = owner_->CurrentCategoryIndex();
        if (current >= 0) selY_ = RowTop(current);
    }
}

void Sidebar::OnModelChanged() {
    if (hoverIndex_ >= static_cast<int>(owner_ ? owner_->Categories().size() : 0)) hoverIndex_ = kHitNone;
    rowShift_.clear();
    ClampScroll();
}

void Sidebar::RepaintRequested() {}

void Sidebar::SetDropHighlight(int index) {
    if (dropHighlight_ == index) return;
    dropHighlight_ = index;
    if (owner_) owner_->Repaint();
}

void Sidebar::EnsureIndexVisible(int index) {
    const float top = static_cast<float>(index) * RowHeight();
    const float bottom = top + RowHeight();
    const float area = ScrollAreaHeight();
    if (top < scroll_) scrollTarget_ = top;
    else if (bottom > scroll_ + area) scrollTarget_ = bottom - area;
    ClampScroll();
    if (owner_) owner_->RequestAnimationFrame();
}

int Sidebar::HitTest(POINT clientPt) const {
    if (!owner_) return kHitNone;
    if (clientPt.x < rect_.left || clientPt.x > rect_.right || clientPt.y < rect_.top ||
        clientPt.y > rect_.bottom) {
        return kHitNone;
    }
    // "+" button
    const float plusTop = PlusTop();
    if (clientPt.y >= plusTop && clientPt.y <= plusTop + kPlusHeight * Scale()) return kHitPlus;
    if (clientPt.y < ScrollAreaTop() || clientPt.y >= ScrollAreaTop() + ScrollAreaHeight()) {
        return kHitNone;
    }

    const int count = static_cast<int>(owner_->Categories().size());
    for (int i = 0; i < count; ++i) {
        const float top = RowTop(i);
        if (clientPt.y >= top && clientPt.y < top + RowHeight()) return i;
    }
    return kHitNone;
}

int Sidebar::InsertIndexFor(float y) const {
    const int count = owner_ ? static_cast<int>(owner_->Categories().size()) : 0;
    if (count <= 0) return 0;
    // The dragged row leaves a hole, so the row under the pointer is the target
    // index in the final order.
    const float offset = (y - ScrollAreaTop() + scroll_) / RowHeight();
    const int index = static_cast<int>(std::floor(offset));
    return std::clamp(index, 0, count - 1);
}

void Sidebar::Paint(ID2D1RenderTarget* target, const TextFormats& fonts) {
    if (!target || !owner_) return;
    const float scale = Scale();
    const Theme& theme = owner_->GetTheme();

    if (!theme.glass) {
        // Classic paints an opaque rail; the glass style lets the backdrop show
        // through and only lays a translucent slab on top of it.
        auto background = MakeBrush(target, theme.sidebarBackground);
        target->FillRectangle(rect_, background.Get());
    }

    if (theme.glass) {
        // A single frosted slab: translucent fill, a hairline outline and a soft
        // highlight down the inner edge so it reads as a pane with thickness.
        const float slabInset = 6.0f * scale;
        const D2D1_RECT_F slab = D2D1::RectF(rect_.left + slabInset, rect_.top + slabInset * 0.5f,
                                             rect_.right - slabInset, rect_.bottom - slabInset);
        const float slabRadius = 10.0f * scale;
        if (auto fill = MakeBrush(target, theme.glassFill)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(slab, slabRadius, slabRadius), fill.Get());
        }
        if (auto stroke = MakeBrush(target, theme.glassStroke)) {
            target->DrawRoundedRectangle(D2D1::RoundedRect(slab, slabRadius, slabRadius),
                                         stroke.Get(), 1.0f);
        }
        if (auto sheen = MakeBrush(target, theme.glassSheen)) {
            // Top inner highlight, fading to nothing half way down the slab.
            const D2D1_GRADIENT_STOP stops[2] = {
                {0.0f, theme.glassSheen},
                {1.0f, ColorWithAlpha(theme.glassSheen, 0.0f)},
            };
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> collection;
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> brush;
            if (SUCCEEDED(target->CreateGradientStopCollection(stops, 2, D2D1_GAMMA_2_2,
                                                              D2D1_EXTEND_MODE_CLAMP, &collection)) &&
                collection &&
                SUCCEEDED(target->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(
                        D2D1::Point2F(slab.left, slab.top), D2D1::Point2F(slab.left, slab.top + slabRadius * 3.0f)),
                    collection.Get(), &brush))) {
                target->FillRectangle(D2D1::RectF(slab.left + slabRadius, slab.top,
                                                  slab.right - slabRadius, slab.top + 1.5f * scale),
                                       brush.Get());
                // Matching reflection along the bottom edge (lavender in the ice
                // theme), so the pane reads as a slab with thickness.
                const D2D1_GRADIENT_STOP bottomStops[2] = {
                    {0.0f, ColorWithAlpha(theme.glassReflection, 0.0f)},
                    {1.0f, theme.glassReflection},
                };
                Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> bottomCollection;
                Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> bottomBrush;
                if (SUCCEEDED(target->CreateGradientStopCollection(
                        bottomStops, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &bottomCollection)) &&
                    bottomCollection &&
                    SUCCEEDED(target->CreateLinearGradientBrush(
                        D2D1::LinearGradientBrushProperties(
                            D2D1::Point2F(slab.left, slab.bottom - slabRadius * 3.0f),
                            D2D1::Point2F(slab.left, slab.bottom)),
                        bottomCollection.Get(), &bottomBrush))) {
                    target->FillRectangle(
                        D2D1::RectF(slab.left + slabRadius, slab.bottom - 1.5f * scale,
                                    slab.right - slabRadius, slab.bottom),
                        bottomBrush.Get());
                };
            }
        }
    }

    const auto& categories = owner_->Categories();
    const int count = static_cast<int>(categories.size());
    const int currentIndex = owner_->CurrentCategoryIndex();
    const float radius = kRadius * scale;

    auto hoverBrush = MakeBrush(target, theme.hover);
    auto selectedBrush = MakeBrush(target, theme.selected);
    auto accentBrush = MakeBrush(target, theme.accent);
    auto textBrush = MakeBrush(target, theme.text);
    auto secondaryBrush = MakeBrush(target, theme.textSecondary);

    IDWriteFactory* dwrite = owner_->DWrite();
    DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};

    const float areaTop = ScrollAreaTop();
    const float areaBottom = areaTop + ScrollAreaHeight();

    target->PushAxisAlignedClip(D2D1::RectF(rect_.left, areaTop, rect_.right, areaBottom),
                                D2D1_ANTIALIAS_MODE_ALIASED);

    // The selection pill is one body that slides between rows (macOS-style),
    // stretching a little while it travels and settling back to the row height.
    if (currentIndex >= 0 && selY_ < 0.0f) {
        const float seedShift =
            rowShift_.count(categories[static_cast<size_t>(currentIndex)].id)
                ? rowShift_[categories[static_cast<size_t>(currentIndex)].id]
                : 0.0f;
        selY_ = RowTop(currentIndex) + seedShift;
        selStretch_ = 0.0f;
    }
    if (currentIndex >= 0 && accentY_ < 0.0f) {
        const float seedShift =
            rowShift_.count(categories[static_cast<size_t>(currentIndex)].id)
                ? rowShift_[categories[static_cast<size_t>(currentIndex)].id]
                : 0.0f;
        accentY_ = RowTop(currentIndex) + RowHeight() * 0.5f + seedShift;
        accentStretch_ = 0.0f;
        accentScale_ = 1.0f;
        lastAccentTick_ = ::GetTickCount64();
    }

    const bool pillHidden =
        (dragging_ || dragSettling_) && dragIndex_ >= 0 && dragIndex_ == currentIndex;
    if (currentIndex >= 0 && selY_ >= 0.0f && selectedBrush && !pillHidden) {
        const float pad = kSidePadding * scale;
        // Directional deformation: the leading edge reaches out first, the trailing
        // edge arrives late, so the capsule reads as liquid rather than a sliding
        // block. Travel is normalised so the shape settles on arrival.
        const float travel = std::clamp(selTravel_, 0.0f, 1.0f);
        const float lead = travel * 7.0f * scale;    // 4-8 DIP
        const float trail = travel * 3.5f * scale;
        const float leadingDown = (selDirection_ >= 0) ? lead : trail;
        const float trailingDown = (selDirection_ >= 0) ? trail : lead;
        float top = selY_ - trailingDown;
        float bottom = selY_ + RowHeight() + leadingDown;
        const float stretch = lead + trail;
        top = std::max(top, areaTop);
        bottom = std::min(bottom, areaBottom);
        if (bottom > top + 2.0f) {
            const D2D1_RECT_F pill = D2D1::RectF(rect_.left + pad, top, rect_.right - pad, bottom);
            const float pillRadius = std::min(radius + stretch * 0.5f, (bottom - top) * 0.5f);

            if (theme.jelly) {
                // 冰果冻 capsule: a soft halo, a vertical jelly gradient, a bright
                // inner highlight along the top, and a pink reflection at the foot.
                // Cached resources: creating the gradient and five brushes per
                // frame was what made the jelly capsule hitch while travelling.
                if (ID2D1SolidColorBrush* glow = CachedBrush(target, theme.jellyGlow)) {
                    const float spread = 3.0f * scale;
                    const D2D1_RECT_F halo =
                        D2D1::RectF(pill.left - spread, pill.top - spread * 0.4f,
                                    pill.right + spread, pill.bottom + spread);
                    target->FillRoundedRectangle(
                        D2D1::RoundedRect(halo, pillRadius + spread, pillRadius + spread), glow);
                }

                if (!jellyStops_ || !jellyBody_) {
                    const D2D1_GRADIENT_STOP stops[2] = {
                        {0.0f, theme.jellyTop},
                        {1.0f, theme.jellyBottom},
                    };
                    if (SUCCEEDED(target->CreateGradientStopCollection(stops, 2, D2D1_GAMMA_2_2,
                                                                       D2D1_EXTEND_MODE_CLAMP,
                                                                       jellyStops_.GetAddressOf())) &&
                        jellyStops_ &&
                        SUCCEEDED(target->CreateLinearGradientBrush(
                            D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.0f, 0.0f),
                                                                D2D1::Point2F(0.0f, 1.0f)),
                            jellyStops_.Get(), jellyBody_.GetAddressOf()))) {
                    } else {
                        jellyBody_.Reset();
                    }
                }
                if (jellyBody_) {
                    // Vertical unit gradient scaled onto the capsule: one matrix
                    // change per frame instead of a new brush.
                    const D2D1_MATRIX_3X2_F scaleMatrix =
                        D2D1::Matrix3x2F::Scale(1.0f, std::max(1.0f, pill.bottom - pill.top)) *
                        D2D1::Matrix3x2F::Translation(0.0f, pill.top);
                    jellyBody_->SetTransform(scaleMatrix);
                    target->FillRoundedRectangle(D2D1::RoundedRect(pill, pillRadius, pillRadius),
                                                 jellyBody_.Get());
                }

                if (auto rim = CachedBrush(target, theme.jellyEdge)) {
                    target->DrawRoundedRectangle(D2D1::RoundedRect(pill, pillRadius, pillRadius),
                                                 rim, 1.0f);
                }
                // Thickness, top: a soft band of light just inside the upper edge.
                if (auto sheen = CachedBrush(target, theme.glassSheen)) {
                    const float inset = pillRadius * 0.7f;
                    const D2D1_ROUNDED_RECT upper = D2D1::RoundedRect(
                        D2D1::RectF(pill.left + inset, pill.top + 0.8f * scale, pill.right - inset,
                                    pill.top + 3.4f * scale),
                        2.0f * scale, 2.0f * scale);
                    target->FillRoundedRectangle(upper, sheen);
                }
                // Thickness, bottom: a slightly darker inner line so the jelly
                // looks like it ends in a curve rather than a flat cut.
                if (auto foot = CachedBrush(target, ColorWithAlpha(theme.accent, 0.18f))) {
                    const float inset = pillRadius * 0.7f;
                    const D2D1_RECT_F lower =
                        D2D1::RectF(pill.left + inset, pill.bottom - 3.2f * scale,
                                    pill.right - inset, pill.bottom - 1.6f * scale);
                    target->FillRoundedRectangle(D2D1::RoundedRect(lower, 1.5f * scale, 1.5f * scale),
                                                 foot);
                }
                // ... and a pale pink reflection where the jelly meets the ground.
                if (auto reflect = CachedBrush(target, ColorWithAlpha(theme.glassReflection,
                                                                   0.55f))) {
                    const float inset = pillRadius * 1.0f;
                    const D2D1_RECT_F reflectRect =
                        D2D1::RectF(pill.left + inset, pill.bottom - 2.4f * scale,
                                    pill.right - inset, pill.bottom - 1.0f * scale);
                    target->FillRectangle(reflectRect, reflect);
                }
            } else if (theme.lavender) {
                // A thin sheet of glass: little central fill so the ground shows
                // through, a lens band just inside the rim, then the edge light.
                // A soft lift behind the sheet so it floats instead of sitting flat.
                if (auto lift = MakeBrush(target, D2D1::ColorF(0.45f, 0.40f, 0.72f, 0.10f))) {
                    const D2D1_RECT_F halo = D2D1::RectF(pill.left - 1.0f * scale,
                                                         pill.top + 2.0f * scale,
                                                         pill.right + 1.0f * scale,
                                                         pill.bottom + 3.0f * scale);
                    target->FillRoundedRectangle(
                        D2D1::RoundedRect(halo, pillRadius, pillRadius), lift.Get());
                }
                if (auto sheet = MakeBrush(target, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.38f))) {
                    target->FillRoundedRectangle(D2D1::RoundedRect(pill, pillRadius, pillRadius),
                                                 sheet.Get());
                }
                // Lens effect: the ring closest to the arc shifts colour slightly.
                if (auto lens = MakeBrush(target, ColorWithAlpha(theme.glassReflection, 0.26f))) {
                    const float inset = 1.4f * scale;
                    const D2D1_RECT_F inner =
                        D2D1::RectF(pill.left + inset, pill.top + inset, pill.right - inset,
                                    pill.bottom - inset);
                    target->DrawRoundedRectangle(
                        D2D1::RoundedRect(inner, std::max(0.0f, pillRadius - inset),
                                          std::max(0.0f, pillRadius - inset)),
                        lens.Get(), 2.6f * scale);
                }
                if (auto rim = MakeBrush(target, ColorWithAlpha(theme.glassSheen, 0.85f))) {
                    target->DrawRoundedRectangle(D2D1::RoundedRect(pill, pillRadius, pillRadius),
                                                 rim.Get(), 1.1f * scale);
                }
            } else {
                target->FillRoundedRectangle(D2D1::RoundedRect(pill, pillRadius, pillRadius),
                                             selectedBrush.Get());
            }

            if (theme.lavender) {
                // Light runs along the leading arc while the glass slides: the
                // lower arcs on the way down, the upper edge on the way up, and a
                // faint lilac reflection on the opposite side.
                const float span = pill.right - pill.left;
                const float inset = pillRadius * 0.9f;
                const float intensity = 0.55f + 0.45f * travel;
                const float y = (selDirection_ >= 0) ? pill.bottom - 1.4f * scale
                                                    : pill.top + 0.6f * scale;
                if (auto light = MakeBrush(target, ColorWithAlpha(theme.glassSheen,
                                                                  intensity))) {
                    // The lit segment is longer at the leading end, then fades.
                    const float litWidth = span * (0.36f + 0.20f * travel);
                    const float start = (selDirection_ >= 0)
                                            ? pill.left + span * 0.34f
                                            : pill.right - span * 0.34f - litWidth;
                    const D2D1_RECT_F lit =
                        D2D1::RectF(start, y, start + litWidth, y + 1.4f * scale);
                    target->FillRectangle(lit, light.Get());
                }
                if (auto mirror = MakeBrush(target, ColorWithAlpha(theme.glassReflection,
                                                                   0.28f + 0.22f * travel))) {
                    const float reflectY = (selDirection_ >= 0) ? pill.top + 0.6f * scale
                                                                : pill.bottom - 1.8f * scale;
                    const D2D1_RECT_F reflect =
                        D2D1::RectF(pill.left + inset, reflectY, pill.right - inset,
                                    reflectY + 1.2f * scale);
                    target->FillRectangle(reflect, mirror.Get());
                }
            }

            if (theme.glass && !theme.jelly && !theme.lavender) {
                // A short piece of light slides along the edge while the capsule
                // travels, with a faint lilac reflection trailing on the other side.
                const float span = pill.right - pill.left;
                const float glide = 0.18f + 0.30f * travel;  // moves toward the lead
                const float lightW = span * (0.34f - 0.10f * travel);
                const float lightX = pill.left + span * (0.10f + glide * 0.55f);
                const float lightAlpha = 0.55f + 0.45f * travel;

                if (auto highlight = MakeBrush(target, ColorWithAlpha(theme.glassSheen, lightAlpha))) {
                    const D2D1_RECT_F sheenRect =
                        D2D1::RectF(lightX, top + 1.0f * scale, lightX + lightW, top + 2.2f * scale);
                    target->FillRectangle(sheenRect, highlight.Get());
                }
                // The edge that is moving catches a cool white line: bottom edge
                // when travelling down, top edge when travelling up.
                if (auto edge = MakeBrush(target, ColorWithAlpha(theme.glassSheen,
                                                                 0.45f * travel))) {
                    const float inset = pillRadius * 1.1f;
                    const float y = (selDirection_ >= 0) ? bottom - 1.6f * scale : top + 0.6f * scale;
                    const D2D1_RECT_F line =
                        D2D1::RectF(pill.left + inset, y, pill.right - inset, y + 1.2f * scale);
                    target->FillRectangle(line, edge.Get());
                }
                // A faint cool rim stays after the capsule settles.
                if (auto rim = MakeBrush(target, ColorWithAlpha(theme.glassSheen,
                                                               0.22f * (1.0f - travel)))) {
                    const float inset = pillRadius * 1.1f;
                    const D2D1_RECT_F rimLine =
                        D2D1::RectF(pill.left + inset, top + 0.6f * scale, pill.right - inset,
                                    top + 1.4f * scale);
                    target->FillRectangle(rimLine, rim.Get());
                }
            }

        }
    }

    // Accent bar: a soft droplet with its own eased motion. It glides to the new
    // row like a tab indicator, stretches along the travel direction while moving,
    // and pulses in size (uniform scale) on every tab switch before relaxing to
    // its resting 3 x 16 DIP size without any spring bounce.
    if (currentIndex >= 0 && accentY_ >= 0.0f && accentBrush && !pillHidden) {
        const float barScale = std::clamp(accentScale_, 0.82f, 1.45f);
        const float baseWidth = 3.0f * scale;
        const float barWidth = baseWidth * barScale;
        const float restHeight = 16.0f * scale * barScale;
        const float barHeight = restHeight +
                                std::clamp(accentStretch_, 0.0f, 10.0f * scale) * barScale;
        // Scale around the resting bar's centre so growth is symmetric and the
        // left ink edge stays put at rest.
        const float centerX = rect_.left + kSidePadding * scale + 3.0f * scale + baseWidth * 0.5f;
        const float barX = centerX - barWidth * 0.5f;
        const float barTop = std::clamp(accentY_ - barHeight * 0.5f,
                                        areaTop + 1.0f * scale,
                                        std::max(areaTop + 1.0f * scale,
                                                 areaBottom - barHeight - 1.0f * scale));
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(barX, barTop, barX + barWidth, barTop + barHeight),
                              barWidth * 0.5f, barWidth * 0.5f),
            accentBrush.Get());
    }

    for (int i = 0; i < count; ++i) {
        // The dragged row is drawn floating above the list instead.
        if ((dragging_ || dragSettling_) && i == dragIndex_) continue;
        const float shift = rowShift_.count(categories[i].id) ? rowShift_[categories[i].id] : 0.0f;
        RECT row = RowRect(i);
        row.top += static_cast<LONG>(shift);
        row.bottom += static_cast<LONG>(shift);
        if (row.bottom < areaTop || row.top > areaBottom) continue;

        const bool selected = (i == currentIndex);
        const bool hovered = (i == hoverIndex_) || (i == dropHighlight_);
        const D2D1_RECT_F rowRect = D2D1::RectF(static_cast<float>(row.left), static_cast<float>(row.top),
                                                static_cast<float>(row.right), static_cast<float>(row.bottom));
        if (!selected && hovered) {
            const D2D1_COLOR_F hoverColor = (i == dropHighlight_)
                                                ? ColorWithAlpha(theme.accent, 0.18f)
                                                : theme.hover;
            auto brush = MakeBrush(target, hoverColor);
            target->FillRoundedRectangle(D2D1::RoundedRect(rowRect, radius, radius), brush.Get());
        }

        if (dwrite && fonts.category) {
            Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
            const float textLeft = rowRect.left + 16.0f * scale;
            const float textWidth = std::max(8.0f, rowRect.right - textLeft - 6.0f * scale);
            const float textHeight = rowRect.bottom - rowRect.top;
            if (SUCCEEDED(dwrite->CreateTextLayout(categories[i].name.c_str(),
                                                   static_cast<UINT32>(categories[i].name.size()),
                                                   fonts.category.Get(), textWidth, textHeight,
                                                   &layout)) &&
                layout) {
                layout->SetTrimming(&trimming, nullptr);
                target->DrawTextLayout(D2D1::Point2F(textLeft, rowRect.top), layout.Get(),
                                       selected || hovered ? textBrush.Get() : textBrush.Get());
            }
        }
    }

    // The dragged row rides above everything else in the rail.
    if ((dragging_ || dragSettling_) && dragIndex_ >= 0 && dragIndex_ < count && fonts.category) {
        const int sourceIndex = dragIndex_;
        const float rowH = RowHeight();
        const float pad = kSidePadding * scale;
        const D2D1_RECT_F floating =
            D2D1::RectF(rect_.left + pad, dragY_, rect_.right - pad, dragY_ + rowH);
        const float floatRadius = std::min(radius, rowH * 0.5f);

        // Near-opaque ground so the rows passing underneath never show through.
        const D2D1_COLOR_F ground = ColorWithAlpha(theme.menuFill, 0.96f);
        if (auto shadow = MakeBrush(target, ColorWithAlpha(theme.menuBorder, 0.30f * dragShadow_))) {
            const D2D1_RECT_F under = D2D1::RectF(floating.left + 0.5f * scale,
                                                  floating.top + 2.0f * scale,
                                                  floating.right + 0.5f * scale,
                                                  floating.bottom + 2.5f * scale);
            target->FillRoundedRectangle(
                D2D1::RoundedRect(under, floatRadius, floatRadius), shadow.Get());
        }
        if (auto fill = MakeBrush(target, ground)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(floating, floatRadius, floatRadius),
                                         fill.Get());
        }
        // The selection pill rides with the card (drawn over the opaque ground so
        // its tint is actually visible), which keeps the open category obvious
        // while it is being moved.
        if (selectedBrush && dragIndex_ == currentIndex) {
            target->FillRoundedRectangle(D2D1::RoundedRect(floating, floatRadius, floatRadius),
                                         selectedBrush.Get());
        }
        if (auto edge = MakeBrush(target, ColorWithAlpha(theme.glassSheen,
                                                         0.70f * dragShadow_ + 0.30f))) {
            target->DrawRoundedRectangle(D2D1::RoundedRect(floating, floatRadius, floatRadius),
                                         edge.Get(), 1.0f);
        }
        // The accent marker follows the open category, which is the dragged row.
        if (accentBrush && dragIndex_ == currentIndex) {
            const float barWidth = 3.0f * scale;
            const float barHeight = 16.0f * scale;
            const float barX = floating.left + 3.0f * scale;
            const float barY = (floating.top + floating.bottom) * 0.5f - barHeight * 0.5f;
            target->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(barX, barY, barX + barWidth, barY + barHeight),
                                  barWidth * 0.5f, barWidth * 0.5f),
                accentBrush.Get());
        }


        const std::wstring& name = categories[static_cast<size_t>(sourceIndex)].name;
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        const float textLeft = floating.left + 16.0f * scale;
        const float textWidth = std::max(8.0f, floating.right - textLeft - 6.0f * scale);
        if (SUCCEEDED(dwrite->CreateTextLayout(name.c_str(), static_cast<UINT32>(name.size()),
                                               fonts.category.Get(), textWidth, rowH,
                                               layout.GetAddressOf())) &&
            layout) {
            layout->SetTrimming(&trimming, nullptr);
            target->DrawTextLayout(D2D1::Point2F(textLeft, floating.top), layout.Get(),
                                   textBrush.Get());
        }
    }

    target->PopAxisAlignedClip();

    // "+" button
    const float plusTop = PlusTop();
    const D2D1_RECT_F plusRect = D2D1::RectF(rect_.left + kSidePadding * scale, plusTop,
                                             rect_.right - kSidePadding * scale,
                                             plusTop + kPlusHeight * scale);
    if (hoverPlus_ || pressedIndex_ == kHitPlus) {
        auto brush = MakeBrush(target, theme.hover);
        target->FillRoundedRectangle(D2D1::RoundedRect(plusRect, radius, radius), brush.Get());
    }
    if (dwrite && fonts.category) {
        Microsoft::WRL::ComPtr<IDWriteTextFormat> plusFormat;
        if (SUCCEEDED(dwrite->CreateTextFormat(
                kUiFontFamily, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, 15.0f * scale, L"zh-cn", &plusFormat)) &&
            plusFormat) {
            plusFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            plusFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            const std::wstring plus = L"+";
            // Centre on the whole button (the old +8px inset pushed it off centre
            // once the sidebar was widened).
            target->DrawTextW(plus.c_str(), 1, plusFormat.Get(), plusRect,
                              secondaryBrush.Get());
        }
    }

    // Scrollbar: never auto-hides. It stays visible while the list overflows and
    // only brightens while the pointer is over the rail, so it reads as part of
    // the sidebar instead of a floating hint.
    const float contentHeight = static_cast<float>(count) * RowHeight();
    const float area = ScrollAreaHeight();
    if (contentHeight > area + 1.0f && scrollbarAlpha_ > 0.02f) {
        const float trackX = rect_.right - 6.0f * scale;
        const float trackWidth = 4.0f * scale;
        const float thumbHeight = std::max(28.0f * scale, area * area / contentHeight);
        const float maximum = contentHeight - area;
        const float position = maximum > 0.0f ? (scroll_ / maximum) * (area - thumbHeight) : 0.0f;

        D2D1_COLOR_F colour = theme.scrollThumb;
        colour.a = std::min(1.0f, colour.a * scrollbarAlpha_);
        auto thumb = MakeBrush(target, colour);
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(trackX, areaTop + position, trackX + trackWidth,
                                          areaTop + position + thumbHeight),
                              trackWidth * 0.5f, trackWidth * 0.5f),
            thumb.Get());
    }
}

bool Sidebar::Animate(float dtSeconds) {
    bool active = false;
    const float scrollBefore = scroll_;

    if (std::fabs(scrollTarget_ - scroll_) > 0.5f) {
        scroll_ = Ease(scroll_, scrollTarget_, dtSeconds);
        active = true;
    } else if (scroll_ != scrollTarget_) {
        scroll_ = scrollTarget_;
    }
    const bool scrollingNow = std::fabs(scroll_ - scrollBefore) > 0.01f;
    if (scrollingNow) lastScrollTick_ = ::GetTickCount64();

    // The category rail's scrollbar appears while the pointer is over the rail or
    // just after scrolling, then fades away again.
    const ULONGLONG now = ::GetTickCount64();
    const bool recentlyScrolled = lastScrollTick_ != 0 && now - lastScrollTick_ < 700;
    const float alphaTarget = (hoverInside_ || recentlyScrolled) ? 1.0f : 0.0f;
    if (std::fabs(scrollbarAlpha_ - alphaTarget) > 0.01f) {
        scrollbarAlpha_ = Ease(scrollbarAlpha_, alphaTarget, dtSeconds);
        active = true;
    } else {
        scrollbarAlpha_ = alphaTarget;
    }

    // Selection pill: clock-driven, see UpdatePill().
    if (scrollingNow) {
        selY_ = owner_ ? RowTop(std::max(0, owner_->CurrentCategoryIndex())) : selY_;
        selFrom_ = selY_;
        selTo_ = selY_;
        selTravel_ = 0.0f;
        selStretch_ = 0.0f;
        accentY_ = -1.0f;
        accentStretch_ = 0.0f;
        accentScale_ = 1.0f;
    }
    UpdatePill();
    if (std::fabs(selTo_ - selY_) > 0.4f) active = true;
    if (AnimateAccentBar()) active = true;

    if (dragging_ && !dragSettling_) {
        // A short, critically damped follow: the card trails the pointer by a few
        // milliseconds, which reads as weight rather than latency.
        if (std::fabs(dragTargetY_ - dragY_) > 0.3f) {
            dragY_ = Ease(dragY_, dragTargetY_, dtSeconds, 0.022f);
            active = true;
        } else if (dragY_ != dragTargetY_) {
            dragY_ = dragTargetY_;
            active = true;
        }
    }

    if (dragging_ && !dragSettling_ && std::fabs(autoScroll_) > 0.01f) {
        // 260 DIP/s at the very edge, tapering to zero at the zone boundary.
        const float before = scrollTarget_;
        scroll_ += autoScroll_ * 260.0f * Scale() * dtSeconds;
        ClampScroll();
        scrollTarget_ = scroll_;
        if (scroll_ != before) {
            // The hole follows the list, not the pointer.
            insertIndex_ = InsertIndexFor(static_cast<float>(dragPoint_.y));
            active = true;
            if (owner_) owner_->Repaint();
        }
    }

    if (dragSettling_ && owner_) {
        // Clock-driven landing so it shares one timeline with the rows that are
        // still easing into their new positions: same duration, same curve.
        const float targetTop = RowTop(dragSettleTarget_);
        if (settleTick_ == 0) {
            settleTick_ = ::GetTickCount64();
            dragSettleFromY_ = dragY_;
        }
        const float t = std::clamp(static_cast<float>(::GetTickCount64() - settleTick_) / 1000.0f /
                                       kSettleSeconds,
                                   0.0f, 1.0f);
        const float k = 1.0f - std::pow(1.0f - t, 3.0f);  // ease-out cubic
        dragY_ = dragSettleFromY_ + (targetTop - dragSettleFromY_) * k;
        dragShadow_ = 1.0f - k;
        if (t < 1.0f) {
            active = true;
        } else {
            // Visual clean-up only: the order and the selection were committed on
            // release, so nothing here may touch the model again.
            dragY_ = targetTop;
            dragSettling_ = false;
            dragging_ = false;
            dragIndex_ = kHitNone;
            dragShadow_ = 1.0f;
            settleTick_ = 0;
            if (owner_) owner_->Repaint();
            return false;
        }
    }

    const int count = owner_ ? static_cast<int>(owner_->Categories().size()) : 0;
    for (int i = 0; i < count; ++i) {
        const std::wstring& id = owner_->Categories()[i].id;
        float targetShift = 0.0f;
        if (dragging_ && dragIndex_ >= 0 && i != dragIndex_) {
            if (dragIndex_ < insertIndex_ && i > dragIndex_ && i <= insertIndex_) targetShift = -RowHeight();
            if (dragIndex_ > insertIndex_ && i >= insertIndex_ && i < dragIndex_) targetShift = RowHeight();
        }
        float& current = rowShift_[id];
        if (std::fabs(targetShift - current) > 0.4f) {
            current = Ease(current, targetShift, dtSeconds);
            active = true;
        } else if (current != targetShift) {
            current = targetShift;
        }
    }
    return active;
}

ID2D1SolidColorBrush* Sidebar::CachedBrush(ID2D1RenderTarget* target,
                                          const D2D1_COLOR_F& colour) {
    if (!target) return nullptr;
    const unsigned long long key = ColourKey(colour);
    auto found = brushCache_.find(key);
    if (found != brushCache_.end() && found->second) return found->second.Get();
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target->CreateSolidColorBrush(colour, brush.GetAddressOf())) || !brush) {
        return nullptr;
    }
    brushCache_[key] = brush;
    return brush.Get();
}

void Sidebar::UpdatePill() {
    if (!owner_) return;
    const int current = owner_->CurrentCategoryIndex();
    if (current < 0 || current >= static_cast<int>(owner_->Categories().size())) return;

    const auto& cats = owner_->Categories();
    const auto shiftIt = rowShift_.find(cats[static_cast<size_t>(current)].id);
    const float shift = shiftIt != rowShift_.end() ? shiftIt->second : 0.0f;
    const float target = RowTop(current) + shift;
    const ULONGLONG now = ::GetTickCount64();

    if (selY_ < 0.0f) {
        selY_ = selFrom_ = selTo_ = target;
        selStart_ = now;
        lastPillTick_ = now;
        selTravel_ = 0.0f;
        selStretch_ = 0.0f;
        return;
    }

    // While rows are being shifted by a drag the pill tracks them directly.
    if (std::fabs(shift) > 0.1f) {
        selY_ = selFrom_ = selTo_ = target;
        selStart_ = now;
        lastPillTick_ = now;
        selTravel_ = 0.0f;
        selStretch_ = 0.0f;
        return;
    }

    // Only advance once per frame: UpdatePill() is called from both the animation
    // tick and Paint. Repeated calls in the same millisecond would double the step.
    if (now == lastPillTick_) {
        if (std::fabs(target - selY_) > 0.35f && owner_) owner_->RequestAnimationFrame();
        return;
    }

    // Critically damped follow instead of a restart-every-click tween. A burst of
    // clicks now only changes the direction; the velocity never jumps, which is
    // what made rapid switching look jittery.
    const float dt = std::clamp(static_cast<float>(now - lastPillTick_) / 1000.0f, 0.0f, 0.05f);
    lastPillTick_ = now;
    selStart_ = now;
    selTo_ = target;
    selDirection_ = (target >= selY_) ? 1.0f : -1.0f;

    const bool jelly = owner_->GetTheme().jelly;
    const float tau = jelly ? 0.085f : 0.055f;   // jelly settles a little softer
    const float k = 1.0f - std::exp(-dt / tau);
    selY_ += (target - selY_) * k;
    if (std::fabs(target - selY_) < 0.4f) {
        selY_ = target;
        selFrom_ = target;
    } else {
        owner_->RequestAnimationFrame();
    }

    // Deformation follows the remaining distance, and drops to zero on arrival so
    // the capsule never wobbles after the list has already settled.
    const float remaining = std::fabs(target - selY_);
    selTravel_ = std::clamp(remaining / RowHeight(), 0.0f, 1.0f);
    selStretch_ = remaining < 0.6f ? 0.0f : std::min(8.0f * Scale(), remaining * 0.45f);
}

bool Sidebar::AnimateAccentBar() {
    if (!owner_) return false;
    const auto& categories = owner_->Categories();
    const int current = owner_->CurrentCategoryIndex();
    if (current < 0 || current >= static_cast<int>(categories.size())) return false;
    const std::wstring& categoryId = categories[static_cast<size_t>(current)].id;
    const auto shiftIt = rowShift_.find(categoryId);
    const float shift = shiftIt != rowShift_.end() ? shiftIt->second : 0.0f;
    const float target = RowTop(current) + RowHeight() * 0.5f + shift;
    const ULONGLONG now = ::GetTickCount64();
    if (accentY_ < 0.0f) {
        accentY_ = target;
        accentStretch_ = 0.0f;
        accentScale_ = 1.0f;
        lastAccentTick_ = now;
        return false;
    }
    // Rows in motion (drag/reorder/scroll) move the indicator rigidly with them.
    if (dragging_ || dragSettling_ || std::fabs(shift) > 0.1f) {
        accentY_ = target;
        accentStretch_ = 0.0f;
        accentScale_ = 1.0f;
        lastAccentTick_ = now;
        return false;
    }
    if (now == lastAccentTick_) {
        return std::fabs(target - accentY_) > 0.1f || accentStretch_ > 0.04f ||
               std::fabs(accentScale_ - 1.0f) > 0.002f;
    }
    const float dt = std::clamp(static_cast<float>(now - lastAccentTick_) / 1000.0f, 0.0f, 0.05f);
    lastAccentTick_ = now;

    // Plain ease-out follow, no spring: position approaches the target
    // monotonically and can never overshoot or rebound.
    const float previousY = accentY_;
    const float k = 1.0f - std::exp(-dt / 0.060f);
    accentY_ += (target - accentY_) * k;
    if (std::fabs(target - accentY_) < 0.15f) accentY_ = target;
    const float speed = dt > 0.0f ? std::fabs(accentY_ - previousY) / dt : 0.0f;

    // Stretch along the travel direction with speed, then relax quickly to the
    // resting height. Both envelopes are monotonic: no shake or rebound.
    const float stretchTarget = std::min(10.0f * Scale(), speed * 0.0048f);
    const float stretchFollow = 1.0f - std::exp(-dt / 0.020f);
    accentStretch_ += (stretchTarget - accentStretch_) * stretchFollow;
    if (stretchTarget < 0.04f && accentStretch_ < 0.06f) accentStretch_ = 0.0f;

    // Uniform scale: grows smoothly while a switch is in progress and relaxes
    // back to 1 as the bar reaches its row. It is an exponential envelope, not
    // a spring, so there is no overshoot bounce or ringing on rapid switches.
    const float progress = std::clamp(std::fabs(target - accentY_) / std::max(1.0f, RowHeight()),
                                      0.0f, 1.0f);
    const float scaleTarget = 1.0f + 0.30f * progress;
    accentScale_ += (scaleTarget - accentScale_) * (1.0f - std::exp(-dt / 0.030f));
    if (progress <= 0.0f && accentScale_ < 1.003f) accentScale_ = 1.0f;

    return std::fabs(target - accentY_) > 0.1f || accentStretch_ > 0.04f ||
           std::fabs(accentScale_ - 1.0f) > 0.002f;
}

void Sidebar::OnMouseMove(POINT clientPt) {
    const bool wasInside = hoverInside_;
    hoverInside_ = clientPt.x >= rect_.left && clientPt.x <= rect_.right &&
                   clientPt.y >= rect_.top && clientPt.y <= rect_.bottom;
    if (hoverInside_ != wasInside && owner_) {
        // Either direction: the scrollbar has to fade in or out.
        owner_->RequestAnimationFrame();
    }
    const int hit = HitTest(clientPt);
    const int newHover = hit >= 0 ? hit : kHitNone;
    const bool newHoverPlus = (hit == kHitPlus);
    if (newHover != hoverIndex_ || newHoverPlus != hoverPlus_) {
        hoverIndex_ = newHover;
        hoverPlus_ = newHoverPlus;
        if (owner_) owner_->Repaint();
    }

    if (pressing_ && pressedIndex_ >= 0 && !dragging_) {
        const int dx = std::abs(clientPt.x - pressPoint_.x);
        const int dy = std::abs(clientPt.y - pressPoint_.y);
        if (dx > ::GetSystemMetrics(SM_CXDRAG) || dy > ::GetSystemMetrics(SM_CYDRAG)) {
            dragging_ = true;
            dragIndex_ = pressedIndex_;
            insertIndex_ = dragIndex_;
            dragSettling_ = false;
            const auto& cats = owner_ ? owner_->Categories() : std::vector<Category>();
            if (pressedIndex_ >= 0 && pressedIndex_ < static_cast<int>(cats.size())) {
                dragCategoryId_ = cats[static_cast<size_t>(pressedIndex_)].id;
            }
            dragGrabOffset_ = static_cast<float>(pressPoint_.y) - RowTop(pressedIndex_);
            dragY_ = RowTop(pressedIndex_);
            dragTargetY_ = dragY_;
            dragShadow_ = 1.0f;
            hoverIndex_ = kHitNone;   // no second ground under the pointer
            hoverPlus_ = false;
            // Picking a tab up also makes it the open category, so the pill and
            // the grid follow the row being moved.
            if (owner_) owner_->SelectCategory(dragIndex_);
            if (owner_) owner_->RequestAnimationFrame();
        }
    }
    if (dragging_ && !dragSettling_) {
        dragPoint_ = clientPt;
        // Only the vertical axis follows the pointer; the text keeps its left edge.
        // The float is eased toward this target in Animate() so fast pointer
        // moves glide instead of stepping.
        const float top = static_cast<float>(clientPt.y) - dragGrabOffset_;
        dragTargetY_ = std::clamp(top, ScrollAreaTop() - RowHeight() * 0.5f,
                                  ScrollAreaTop() + ScrollAreaHeight() - RowHeight() * 0.5f);
        // Near the ends of the rail the list scrolls itself, faster the closer
        // the pointer gets to the edge.
        const float edge = 34.0f * Scale();
        const float areaTop = ScrollAreaTop();
        const float areaBottom = ScrollAreaTop() + ScrollAreaHeight();
        float direction = 0.0f;
        if (static_cast<float>(clientPt.y) < areaTop + edge) {
            direction = -((areaTop + edge - static_cast<float>(clientPt.y)) / edge);
        } else if (static_cast<float>(clientPt.y) > areaBottom - edge) {
            direction = (static_cast<float>(clientPt.y) - (areaBottom - edge)) / edge;
        }
        autoScroll_ = std::clamp(direction, -1.0f, 1.0f);

        const int insert = InsertIndexFor(static_cast<float>(clientPt.y));
        if (insert != insertIndex_) {
            insertIndex_ = insert;
        }
        if (owner_) {
            owner_->RequestAnimationFrame();
            owner_->Repaint();
        }
    }
}

void Sidebar::OnMouseLeave() {
    if (hoverIndex_ != kHitNone || hoverPlus_) {
        hoverIndex_ = kHitNone;
        hoverPlus_ = false;
        if (owner_) owner_->Repaint();
    }
    if (hoverInside_ && owner_) {
        hoverInside_ = false;
        owner_->RequestAnimationFrame();
        owner_->Repaint();
        return;
    }
    hoverInside_ = false;
}

bool Sidebar::OnLeftButtonDown(POINT clientPt) {
    const int hit = HitTest(clientPt);
    if (hit == kHitNone) return false;

    // A new press ends any hand-off in flight: the model is already committed, so
    // only the floating card has to disappear.
    if (dragSettling_) {
        dragSettling_ = false;
        dragIndex_ = kHitNone;
        dragShadow_ = 1.0f;
        if (owner_) owner_->Repaint();
    }

    // If we do not hold the mouse capture, any press/drag still marked as active
    // is left over from an interaction whose mouse-up we never saw (focus stolen,
    // capture lost). Clear it, otherwise this click is treated as the tail of an
    // old drag and the category never switches.
    if (owner_ && ::GetCapture() != owner_->Handle()) {
        pressing_ = false;
        dragging_ = false;
        dragIndex_ = kHitNone;
        rowShift_.clear();
    }
    SetCapture(owner_->Handle());
    pressedIndex_ = hit;
    pressing_ = true;
    dragIndex_ = kHitNone;
    dragging_ = false;
    pressPoint_ = clientPt;
    if (owner_) owner_->Repaint();
    return true;
}

bool Sidebar::OnLeftButtonUp(POINT clientPt) {
    if (!pressing_) return false;
    const int hit = HitTest(clientPt);
    const int pressed = pressedIndex_;
    const bool wasDragging = dragging_;
    const int dragIndex = dragIndex_;
    const int insertIndex = insertIndex_;

    // Finish our own press/drag state before releasing capture: ReleaseCapture
    // sends WM_CAPTURECHANGED synchronously and that handler cancels in-flight
    // drags. The commit below must not be mistaken for an interrupted drag.
    pressing_ = false;
    pressedIndex_ = kHitNone;
    dragging_ = false;
    dragIndex_ = kHitNone;
    insertIndex_ = 0;
    if (::GetCapture() == owner_->Handle()) ::ReleaseCapture();

    if (wasDragging && dragIndex >= 0) {
        // Commit at once: the order is what the preview showed and the selection
        // follows by category id, so a click arriving milliseconds later already
        // sees the final list. Everything below is purely visual.

        // Remember where every row is drawn right now, so none of them snaps when
        // the model changes: each one glides from its old place to its new one.
        std::unordered_map<std::wstring, float> shownY;
        if (owner_) {
            const auto& before = owner_->Categories();
            for (int i = 0; i < static_cast<int>(before.size()); ++i) {
                const std::wstring& id = before[static_cast<size_t>(i)].id;
                const auto it = rowShift_.find(id);
                shownY[id] = RowTop(i) + (it != rowShift_.end() ? it->second : 0.0f);
            }
        }

        const int count = owner_ ? static_cast<int>(owner_->Categories().size()) : 0;
        const int to = std::clamp(insertIndex, 0, std::max(0, count - 1));
        if (dragIndex != to && owner_) owner_->MoveCategoryTo(dragIndex, to);
        if (!dragCategoryId_.empty() && owner_) owner_->SelectCategoryById(dragCategoryId_);

        rowShift_.clear();
        if (owner_) {
            const auto& after = owner_->Categories();
            for (int i = 0; i < static_cast<int>(after.size()); ++i) {
                const std::wstring& id = after[static_cast<size_t>(i)].id;
                const auto it = shownY.find(id);
                if (it == shownY.end()) continue;
                const float delta = it->second - RowTop(i);
                if (std::fabs(delta) > 0.5f) rowShift_[id] = delta;
            }
            // The dragged row itself eases out from under the floating card.
            if (!dragCategoryId_.empty()) rowShift_[dragCategoryId_] = dragY_ - RowTop(to);
        }

        if (owner_ && owner_->AnimationsEnabled() && dragIndex != to) {
            // The floating card is now the only copy of that row; it glides into
            // the slot the model already placed it in.
            dragIndex_ = to;
            insertIndex_ = to;
            dragSettleTarget_ = to;
            dragSettling_ = true;
            dragShadow_ = 1.0f;
            owner_->RequestAnimationFrame();
        } else {
            dragIndex_ = kHitNone;
            insertIndex_ = 0;
            dragSettling_ = false;
            dragShadow_ = 1.0f;
            if (owner_) owner_->Repaint();
        }
        dragCategoryId_.clear();
        return true;
    }

    pressing_ = false;
    pressedIndex_ = kHitNone;
    dragging_ = false;
    dragIndex_ = kHitNone;
    insertIndex_ = 0;
    rowShift_.clear();

    if (pressed == kHitPlus) {
        if (hit == kHitPlus && owner_) owner_->AddCategory();
    } else if (pressed >= 0 && pressed == hit) {
        if (owner_) owner_->SelectCategory(pressed);
    }
    if (owner_) owner_->Repaint();
    return true;
}

bool Sidebar::OnRightButtonDown(POINT clientPt) {
    const int hit = HitTest(clientPt);
    POINT screenPt = clientPt;
    ::ClientToScreen(owner_->Handle(), &screenPt);
    if (hit >= 0) {
        if (owner_) owner_->ShowCategoryMenu(hit, screenPt);
        return true;
    }
    if (clientPt.x >= rect_.left && clientPt.x <= rect_.right && clientPt.y >= rect_.top &&
        clientPt.y <= rect_.bottom) {
        if (owner_) owner_->ShowSidebarMenu(screenPt);
        return true;
    }
    return false;
}

bool Sidebar::OnMouseWheel(POINT clientPt, int delta) {
    if (clientPt.x < rect_.left || clientPt.x > rect_.right || clientPt.y < rect_.top ||
        clientPt.y > rect_.bottom) {
        return false;
    }
    const float step = 60.0f * Scale();
    scrollTarget_ -= static_cast<float>(delta) / WHEEL_DELTA * step;
    ClampScroll();
    if (owner_) owner_->RequestAnimationFrame();
    return true;
}

void Sidebar::CancelDrag() {
    if (!pressing_ && !dragging_ && !dragSettling_) return;
    dragSettling_ = false;
    dragShadow_ = 1.0f;
    pressing_ = false;
    pressedIndex_ = kHitNone;
    dragging_ = false;
    dragIndex_ = kHitNone;
    rowShift_.clear();
    if (::GetCapture() == owner_->Handle()) ::ReleaseCapture();
    if (owner_) owner_->Repaint();
}

} // namespace tb
