#include "Grid.h"

#include "MainWindow.h"
#include "app/DebugLog.h"
#include "core/AppPaths.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace tb {
namespace {

constexpr float kGap = 4.0f;
constexpr float kPadding = 12.0f;
// Shared by all three tiers: icon top inset and icon-to-label gap. With the
// tier table in core/Types.h this leaves the same two-line label band (34 DIP)
// in the 80 / 96 / 112 DIP cells.
constexpr float kIconTop = 8.0f;
constexpr float kLabelGap = 4.0f;

Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> Brush(ID2D1RenderTarget* target,
                                                   const D2D1_COLOR_F& color) {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (target) target->CreateSolidColorBrush(color, &brush);
    return brush;
}

float Ease(float value, float target, float dt, float tau) {
    if (std::fabs(target - value) < 0.4f) return target;
    const float k = 1.0f - std::exp(-dt / tau);
    return value + (target - value) * k;
}

bool PointInRectF(const D2D1_RECT_F& rect, POINT pt) {
    return static_cast<float>(pt.x) >= rect.left && static_cast<float>(pt.x) <= rect.right &&
           static_cast<float>(pt.y) >= rect.top && static_cast<float>(pt.y) <= rect.bottom;
}

} // namespace

void Grid::SetLayoutRect(const D2D1_RECT_F& rect) {
    const bool changed = rect.left != rect_.left || rect.top != rect_.top ||
                         rect.right != rect_.right || rect.bottom != rect_.bottom;
    rect_ = rect;
    if (changed) {
        // Column count is derived from the width, so every cached cell position is
        // stale after a resize. Dropping them makes the next paint lay the grid out
        // from scratch instead of keeping the pre-resize slots (F-03: 自适应).
        cellPos_.clear();
    }
}

void Grid::OnModelChanged(const std::vector<Item>& items) {
    missingCache_.clear();

    // Anything that had a cell but is gone from the list fades out in place.
    for (const auto& entry : cellPos_) {
        bool stillThere = false;
        for (const Item& item : items) {
            if (item.id == entry.first) {
                stillThere = true;
                break;
            }
        }
        if (stillThere) continue;

        Ghost ghost;
        auto known = knownItems_.find(entry.first);
        if (known != knownItems_.end()) {
            ghost.item = known->second;
        } else {
            ghost.item.id = entry.first;
        }
        ghost.x = entry.second.x;
        ghost.y = entry.second.y;
        ghosts_.push_back(std::move(ghost));
    }

    // Drop the bookkeeping of cells that no longer exist.
    for (auto it = cellPos_.begin(); it != cellPos_.end();) {
        bool stillThere = false;
        for (const Item& item : items) {
            if (item.id == it->first) {
                stillThere = true;
                break;
            }
        }
        it = stillThere ? std::next(it) : cellPos_.erase(it);
    }
    for (auto it = knownItems_.begin(); it != knownItems_.end();) {
        bool stillThere = false;
        for (const Item& item : items) {
            if (item.id == it->first) {
                stillThere = true;
                break;
            }
        }
        it = stillThere ? std::next(it) : knownItems_.erase(it);
    }
}

void Grid::SnapToLayout(const std::vector<Item>& items) {
    const Metrics metrics = ComputeMetrics();
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const int slot = DisplaySlot(i);
        if (slot < 0) continue;
        cellPos_[items[static_cast<size_t>(i)].id] = SlotTopLeft(slot, metrics);
        hoverAlpha_[items[static_cast<size_t>(i)].id] = (i == hover_) ? 1.0f : 0.0f;
    }
    ghosts_.clear();
    scroll_ = scrollTarget_;
}

void Grid::OnCategoryChanged() {
    // A soft hand-over: the new list fades and drifts up into place instead of
    // snapping in while the sidebar capsule is still travelling.
    // A second click while the first fade is still running gets a shorter one, so
    // rapid switching does not keep the icons at low opacity.
    const bool alreadyFading = switchFading_;
    switchAlpha_ = alreadyFading ? 0.55f : 0.22f;
    switchTick_ = ::GetTickCount64();
    switchFading_ = true;
    switchQuick_ = alreadyFading;

    settling_ = false;
    settleItemId_.clear();
    cellPos_.clear();
    hoverAlpha_.clear();
    flash_.clear();
    hover_ = -1;
    selected_ = -1;
    pressed_ = -1;
    dragging_ = false;
    pressing_ = false;
    dragIndex_ = -1;
    // Remember where each category was scrolled to, so switching back and forth
    // does not jump to the top and lose the user's place.
    {
        const Category* previous = owner_ ? owner_->CurrentCategory() : nullptr;
        (void)previous;
        if (!categoryId_.empty()) scrollMemory_[categoryId_] = scroll_;
        const Category* current = owner_ ? owner_->CurrentCategory() : nullptr;
        if (current) categoryId_ = current->id;
        const auto remembered = scrollMemory_.find(categoryId_);
        scroll_ = remembered != scrollMemory_.end() ? remembered->second : 0.0f;
        scrollTarget_ = scroll_;
    }
}

void Grid::OnScaleChanged() {
    // Bitmaps and pending decodes were requested for the previous pixel size.
    iconBitmaps_.clear();
    cellPos_.clear();
    warmQueue_.clear();
}

void Grid::SyncCategoryId() {
    const Category* current = owner_ ? owner_->CurrentCategory() : nullptr;
    categoryId_ = current ? current->id : std::wstring();
}

void Grid::SyncShortcutIconTier() {
    if (owner_) iconSizeTier_ = owner_->ShortcutIconTier();
}

void Grid::OnShortcutIconTierChanged(const std::vector<Item>& items) {
    if (!owner_) return;
    const ShortcutIconSize next = owner_->ShortcutIconTier();
    if (next == iconSizeTier_) return;

    // Capture anchors from the geometry that is still on screen, by item id.
    // The first item of the topmost visible row stays at the same offset from
    // the viewport top; the selected item stays selected even if re-finding it
    // is needed after the layout change.
    const Metrics oldMetrics = ComputeMetricsFor(iconSizeTier_);
    const int count = static_cast<int>(items.size());
    std::wstring anchorId;
    float anchorOffset = 0.0f;
    if (count > 0 && oldMetrics.columns > 0) {
        const float oldPitch = oldMetrics.cellH + oldMetrics.gap;
        const int oldRows = (count + oldMetrics.columns - 1) / oldMetrics.columns;
        const int row = std::clamp(static_cast<int>(std::floor(std::max(0.0f, scroll_) / oldPitch)),
                                   0, std::max(0, oldRows - 1));
        const int index = row * oldMetrics.columns;
        if (index >= 0 && index < count) {
            anchorId = items[static_cast<size_t>(index)].id;
            anchorOffset = static_cast<float>(row) * oldPitch - scroll_;
        }
    }
    std::wstring selectedId;
    if (selected_ >= 0 && selected_ < count) selectedId = items[static_cast<size_t>(selected_)].id;

    // Commit the new tier; every calculation below reads the new geometry.
    iconSizeTier_ = next;
    const Metrics newMetrics = ComputeMetricsFor(next);
    const int newColumns = std::max(1, newMetrics.columns);
    float newScroll = 0.0f;
    if (!anchorId.empty()) {
        const float newPitch = newMetrics.cellH + newMetrics.gap;
        for (int i = 0; i < count; ++i) {
            if (items[static_cast<size_t>(i)].id == anchorId) {
                const int row = i / newColumns;
                newScroll = static_cast<float>(row) * newPitch - anchorOffset;
                break;
            }
        }
    }

    // The geometry the transient states were built for is gone: end a drag,
    // a hover, a settle animation or a ghost fade instead of letting them use
    // cells of the old size.
    pressing_ = false;
    dragging_ = false;
    settling_ = false;
    settleItemId_.clear();
    scrollbarDragging_ = false;
    dragIndex_ = -1;
    insertIndex_ = 0;
    pressed_ = -1;
    hover_ = -1;
    ghosts_.clear();
    cellPos_.clear();
    hoverAlpha_.clear();
    flash_.clear();
    warmQueue_.clear();

    // Drop D2D bitmaps for other pixel sizes; same-size buckets stay valid.
    // IconLoader keeps its itemId@px cache, so switching back is instant.
    const std::wstring keepSuffix = L"@" + std::to_wstring(owner_->IconSize());
    for (auto it = iconBitmaps_.begin(); it != iconBitmaps_.end();) {
        const bool keep = it->first.size() >= keepSuffix.size() &&
                          it->first.compare(it->first.size() - keepSuffix.size(), keepSuffix.size(),
                                            keepSuffix) == 0;
        it = keep ? std::next(it) : iconBitmaps_.erase(it);
    }

    selected_ = -1;
    if (!selectedId.empty()) {
        for (int i = 0; i < count; ++i) {
            if (items[static_cast<size_t>(i)].id == selectedId) {
                selected_ = i;
                break;
            }
        }
    }

    scroll_ = scrollTarget_ = std::max(0.0f, newScroll);
    UpdateScrollBounds(items, newMetrics);   // clamp to the new content height

    // Other visited categories keep their remembered browsing position too:
    // translate each stored pixel scroll from the old grid to the new one by
    // the item id in its top visible row, then clamp to that category's range.
    const int oldColumns = std::max(1, oldMetrics.columns);
    const float oldPitch = oldMetrics.cellH + oldMetrics.gap;
    const float newPitch = newMetrics.cellH + newMetrics.gap;
    const int newColumnsForMemory = newColumns;
    const float viewHeight = rect_.bottom - rect_.top - 2.0f * newMetrics.pad;
    const auto maxScrollFor = [&](int itemCount) {
        const int rows = (itemCount + newColumnsForMemory - 1) / newColumnsForMemory;
        const float contentHeight = static_cast<float>(rows) * newPitch - newMetrics.gap;
        return std::max(0.0f, contentHeight - viewHeight);
    };
    std::unordered_map<std::wstring, float> remappedMemory;
    if (owner_) {
        for (const Category& category : owner_->Categories()) {
            if (category.id == categoryId_) continue;
            const auto stored = scrollMemory_.find(category.id);
            if (stored == scrollMemory_.end()) continue;
            const int otherCount = static_cast<int>(category.items.size());
            if (otherCount <= 0) {
                remappedMemory[category.id] = 0.0f;
                continue;
            }
            const float oldScroll = std::max(0.0f, stored->second);
            const int otherOldRows = (otherCount + oldColumns - 1) / oldColumns;
            const int otherOldRow = std::clamp(static_cast<int>(std::floor(oldScroll / oldPitch)), 0,
                                               std::max(0, otherOldRows - 1));
            const int otherIndex = otherOldRow * oldColumns;
            float otherNewScroll = 0.0f;
            if (otherIndex < otherCount) {
                const float otherOffset = static_cast<float>(otherOldRow) * oldPitch - oldScroll;
                const int otherNewRow = otherIndex / newColumnsForMemory;
                otherNewScroll = static_cast<float>(otherNewRow) * newPitch - otherOffset;
            }
            remappedMemory[category.id] = std::clamp(otherNewScroll, 0.0f, maxScrollFor(otherCount));
        }
    }
    scrollMemory_.clear();
    if (!categoryId_.empty()) {
        scrollMemory_[categoryId_] = std::clamp(scrollTarget_, 0.0f, maxScrollFor(count));
        scrollTarget_ = scrollMemory_[categoryId_];
    }
    for (const auto& entry : remappedMemory) scrollMemory_[entry.first] = entry.second;
    SnapToLayout(items);                     // instant re-layout at the new tier
    QueueIconWarmup(items);                  // visible cells are requested first in Paint
    owner_->Repaint();
}

void Grid::ClearBrushCache() {
    brushes_.clear();
    brushTarget_ = nullptr;
}

ID2D1SolidColorBrush* Grid::CachedBrush(ID2D1RenderTarget* target, const D2D1_COLOR_F& color) {
    if (!target) return nullptr;
    if (brushTarget_ != target) {
        brushes_.clear();
        brushTarget_ = target;
    }
    // Quantise alpha a little so a fading colour does not create a brush per frame.
    const auto channel = [](float v) {
        const float clamped = std::min(1.0f, std::max(0.0f, v));
        return static_cast<unsigned int>(clamped * 64.0f + 0.5f);
    };
    const unsigned int key = channel(color.r) | (channel(color.g) << 7) | (channel(color.b) << 14) |
                             (channel(color.a) << 21);
    auto it = brushes_.find(key);
    if (it != brushes_.end()) return it->second.Get();

    if (brushes_.size() > 96) brushes_.clear();
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target->CreateSolidColorBrush(color, &brush)) || !brush) return nullptr;
    ID2D1SolidColorBrush* raw = brush.Get();
    brushes_[key] = std::move(brush);
    return raw;
}

Grid::Metrics Grid::ComputeMetrics() const {
    return ComputeMetricsFor(iconSizeTier_);
}

Grid::Metrics Grid::ComputeMetricsFor(ShortcutIconSize tier) const {
    const float scale = owner_ ? owner_->Scale() : 1.0f;
    const ShortcutIconMetrics spec = ShortcutIconMetricsFor(tier);
    Metrics metrics;
    metrics.cellW = spec.cellDip * scale;
    metrics.cellH = spec.cellDip * scale;
    metrics.gap = kGap * scale;
    metrics.pad = kPadding * scale;
    metrics.iconSize = spec.iconDip * scale;
    const float contentWidth = std::max(0.0f, rect_.right - rect_.left - 2.0f * metrics.pad);
    const int columns = static_cast<int>(
        std::floor((contentWidth + metrics.gap) / (metrics.cellW + metrics.gap)));
    metrics.columns = std::max(1, columns);

    // Spread the leftover width evenly instead of leaving it all on the right;
    // a left-aligned block with a wide empty strip reads as broken (F-03).
    const float usedWidth =
        static_cast<float>(metrics.columns) * metrics.cellW +
        static_cast<float>(metrics.columns - 1) * metrics.gap;
    metrics.originX = rect_.left + metrics.pad + std::max(0.0f, (contentWidth - usedWidth) * 0.5f);
    metrics.originY = rect_.top + metrics.pad;
    return metrics;
}

D2D1_POINT_2F Grid::SlotTopLeft(int slot, const Metrics& metrics) const {
    const int columns = std::max(1, metrics.columns);
    const int column = slot % columns;
    const int row = slot / columns;
    return D2D1::Point2F(metrics.originX + static_cast<float>(column) * (metrics.cellW + metrics.gap),
                         metrics.originY + static_cast<float>(row) * (metrics.cellH + metrics.gap) - scroll_);
}

void Grid::UpdateScrollBounds(const std::vector<Item>& items, const Metrics& metrics) {
    const int count = static_cast<int>(items.size());
    const int rows = (count + metrics.columns - 1) / std::max(1, metrics.columns);
    const float contentHeight = static_cast<float>(rows) * (metrics.cellH + metrics.gap) - metrics.gap;
    const float viewHeight = rect_.bottom - rect_.top - 2.0f * metrics.pad;
    scrollMax_ = std::max(0.0f, contentHeight - viewHeight);
    scroll_ = std::clamp(scroll_, 0.0f, scrollMax_);
    scrollTarget_ = std::clamp(scrollTarget_, 0.0f, scrollMax_);
}

int Grid::DisplaySlot(int modelIndex) const {
    if (dragIndex_ < 0) return modelIndex;
    if (modelIndex == dragIndex_) return -1;
    if (dragIndex_ < insertIndex_) {
        if (modelIndex > dragIndex_ && modelIndex <= insertIndex_) return modelIndex - 1;
    } else if (dragIndex_ > insertIndex_) {
        if (modelIndex >= insertIndex_ && modelIndex < dragIndex_) return modelIndex + 1;
    }
    return modelIndex;
}

int Grid::HitTestIndex(POINT clientPt, const std::vector<Item>& items) const {
    const Metrics metrics = ComputeMetrics();
    const int count = static_cast<int>(items.size());
    for (int i = 0; i < count; ++i) {
        const D2D1_POINT_2F pos = SlotTopLeft(i, metrics);
        const D2D1_RECT_F cell = D2D1::RectF(pos.x, pos.y, pos.x + metrics.cellW, pos.y + metrics.cellH);
        if (PointInRectF(cell, clientPt)) return i;
    }
    return -1;
}

int Grid::SlotIndexAt(POINT clientPt, const std::vector<Item>& items) const {
    const Metrics metrics = ComputeMetrics();
    // Same origin, columns, gap and scroll as SlotTopLeft(): preview, hit
    // testing and the drop all read one grid.
    const float x = static_cast<float>(clientPt.x) - metrics.originX;
    const float y = static_cast<float>(clientPt.y) - metrics.originY + scroll_;
    if (x < 0.0f || y < 0.0f) return 0;
    const int column = static_cast<int>(x / (metrics.cellW + metrics.gap));
    const int row = static_cast<int>(y / (metrics.cellH + metrics.gap));
    const int slot = row * metrics.columns + std::clamp(column, 0, metrics.columns - 1);
    return std::clamp(slot, 0, std::max(0, static_cast<int>(items.size()) - 1));
}

int Grid::ComputeInsertIndex(POINT clientPt, const std::vector<Item>& items) const {
    (void)clientPt;
    // Judge by the centre of the floating card, not by the pointer: grabbing the
    // left or the right edge of an icon then feels the same.
    const Metrics metrics = ComputeMetrics();
    const POINT centre{static_cast<LONG>(dragOrigin_.x + metrics.cellW * 0.5f),
                       static_cast<LONG>(dragOrigin_.y + metrics.cellH * 0.5f)};
    const int candidate = SlotIndexAt(centre, items);
    if (insertIndex_ == candidate || insertIndex_ < 0) return candidate;

    // Hysteresis: only leave the current slot once the centre is clearly closer to
    // the candidate's centre, so hovering near a boundary cannot flicker.
    const auto distanceTo = [&](int slot) {
        const D2D1_POINT_2F pos = SlotTopLeft(slot, metrics);
        const float dx = centre.x - (pos.x + metrics.cellW * 0.5f);
        const float dy = centre.y - (pos.y + metrics.cellH * 0.5f);
        return std::fabs(dx) + std::fabs(dy);
    };
    const float buffer = metrics.cellW * 0.14f;
    if (distanceTo(candidate) + buffer < distanceTo(insertIndex_)) return candidate;
    return insertIndex_;
}

bool Grid::IsMissingItem(const Item& item) {
    auto it = missingCache_.find(item.id);
    if (it != missingCache_.end()) return it->second;

    bool missing = false;
    if (item.IsLink()) {
        // The .lnk copy itself must be a file; what it points at may be a folder.
        const std::wstring linkPath = paths::ItemLinkPath(item.id);
        if (!paths::FileExists(linkPath)) missing = true;
        else if (!item.target.empty() && !paths::TargetExists(item.target)) missing = true;
    } else {
        missing = item.target.empty() || !paths::TargetExists(item.target);
    }
    missingCache_[item.id] = missing;
    return missing;
}

void Grid::QueueIconWarmup(const std::vector<Item>& items) {
    for (const Item& item : items) {
        const std::wstring key = item.id + L"@" + std::to_wstring(owner_ ? owner_->IconSize() : 0);
        if (iconBitmaps_.find(key) == iconBitmaps_.end()) warmQueue_.push_back(item);
    }
}

ID2D1Bitmap* Grid::IconBitmapFor(const Item& item, ID2D1RenderTarget* target, bool priority) {
    if (!owner_ || !target) return nullptr;
    const int px = owner_->IconSize();
    const std::wstring key = item.id + L"@" + std::to_wstring(px);
    auto found = iconBitmaps_.find(key);
    if (found != iconBitmaps_.end()) return found->second.Get();

    IconLoader::Request request;
    request.itemId = item.id;
    request.kind = item.kind;
    request.target = item.target;
    request.linkPath = paths::ItemLinkPath(item.id);
    request.iconPath = item.iconPath;
    request.px = px;

    // Visible tiles ask ahead of background warm-up work for other items.
    const std::shared_ptr<const IconPixels> pixels = owner_->Icons().Lookup(request, priority);
    if (!pixels || pixels->width <= 0) return nullptr;

    Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
    const D2D1_BITMAP_PROPERTIES properties = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    const HRESULT hr = target->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(pixels->width), static_cast<UINT32>(pixels->height)),
        pixels->bgra.data(), static_cast<UINT32>(pixels->width) * 4, properties, &bitmap);
    if (FAILED(hr) || !bitmap) return nullptr;

    iconBitmaps_[key] = bitmap;
    return iconBitmaps_[key].Get();
}

void Grid::DrawCell(ID2D1RenderTarget* target, const TextFormats& fonts, const Item& item,
                    const D2D1_RECT_F& cell, float contentAlpha, float hoverAlpha, bool selected,
                    float flash, bool pressed) {
    const float scale = owner_->Scale();
    const Theme& theme = owner_->GetTheme();
    const float radius = 8.0f * scale;

    // One shape, one radius: the ground, its gradient and the pointer light all
    // live inside the same rounded rect, with no stroke of any kind.
    const D2D1_ROUNDED_RECT card = D2D1::RoundedRect(cell, radius, radius);

    // States are told apart by the brightness of the ground alone.
    //  - resting: nothing at all
    //  - hover:   faint tint
    //  - pressed: a shade deeper than hover
    //  - keyboard focus: the tint stays, one step brighter than hover
    const bool lit = hoverAlpha > 0.01f || selected;
    if (lit) {
        D2D1_COLOR_F base = theme.glass ? theme.tileHover : theme.hover;
        if (pressed) {
            base = theme.tilePress;
        } else if (selected) {
            base = ColorWithAlpha(base, std::min(1.0f, base.a * 1.6f));
        }
        const float alpha = hoverAlpha > 0.01f ? hoverAlpha : 1.0f;
        if (ID2D1SolidColorBrush* ground =
                CachedBrush(target, ColorWithAlpha(base, base.a * alpha))) {
            target->FillRoundedRectangle(card, ground);
        }

        if (theme.glass && hoverAlpha > 0.01f) {
            // The pointer light is the same shape: a soft vertical lift, never a
            // ring, so the corners stay clean.
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
            const D2D1_GRADIENT_STOP points[2] = {
                {0.0f, ColorWithAlpha(theme.glassSheen, 0.16f * hoverAlpha)},
                {1.0f, ColorWithAlpha(theme.glassSheen, 0.0f)},
            };
            if (SUCCEEDED(target->CreateGradientStopCollection(points, 2, D2D1_GAMMA_2_2,
                                                               D2D1_EXTEND_MODE_CLAMP,
                                                               stops.GetAddressOf())) &&
                stops) {
                Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> lift;
                if (SUCCEEDED(target->CreateLinearGradientBrush(
                        D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.0f, cell.top),
                                                            D2D1::Point2F(0.0f, cell.bottom)),
                        stops.Get(), lift.GetAddressOf())) &&
                    lift) {
                    target->FillRoundedRectangle(card, lift.Get());
                }
            }
        }
    }

    Microsoft::WRL::ComPtr<ID2D1Layer> layer;
    const bool dim = contentAlpha < 0.999f;
    if (dim) {
        if (SUCCEEDED(target->CreateLayer(&layer)) && layer) {
            const D2D1_LAYER_PARAMETERS params =
                D2D1::LayerParameters(cell, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                      D2D1::Matrix3x2F::Identity(), contentAlpha, nullptr,
                                      D2D1_LAYER_OPTIONS_NONE);
            target->PushLayer(params, layer.Get());
        }
    }

    const float iconSize = owner_->DisplayIconSize();
    const float iconLeft = cell.left + (cell.right - cell.left - iconSize) * 0.5f;
    const float iconTop = cell.top + kIconTop * scale;
    const D2D1_RECT_F iconRect =
        D2D1::RectF(iconLeft, iconTop, iconLeft + iconSize, iconTop + iconSize);

    ID2D1Bitmap* bitmap = IconBitmapFor(item, target, true);
    if (bitmap) {
        target->DrawBitmap(bitmap, iconRect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    } else {
        ID2D1SolidColorBrush* placeholder = CachedBrush(target, theme.iconPlaceholder);
        // The placeholder follows the tier's icon box; its corner stays in
        // proportion on the 32 DIP small tier.
        const float placeholderRadius = std::min(10.0f * scale, iconSize * 0.25f);
        if (placeholder)
            target->FillRoundedRectangle(
                D2D1::RoundedRect(iconRect, placeholderRadius, placeholderRadius), placeholder);
    }

    if (owner_->DWrite() && fonts.item && !item.name.empty()) {
        FLOAT lineSpacing = 0.0f;
        FLOAT baseline = 0.0f;
        DWRITE_LINE_SPACING_METHOD spacingMethod = DWRITE_LINE_SPACING_METHOD_DEFAULT;
        fonts.item->GetLineSpacing(&spacingMethod, &lineSpacing, &baseline);
        const float fontSize = fonts.item->GetFontSize();
        const float lineHeight = (spacingMethod == DWRITE_LINE_SPACING_METHOD_UNIFORM)
                                     ? lineSpacing
                                     : (lineSpacing > 0.0f ? lineSpacing * fontSize : fontSize * 1.2f);

        const float labelLeft = cell.left + 4.0f * scale;
        const float labelTop = iconRect.bottom + kLabelGap * scale;
        const float labelWidth = std::max(8.0f, (cell.right - cell.left) - 8.0f * scale);
        // Room for exactly two lines, never past the bottom of the cell.
        const float available = std::max(4.0f * scale, (cell.bottom - 2.0f * scale) - labelTop);
        const float labelHeight = std::min(2.0f * lineHeight + 1.0f * scale, available);

        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (labelHeight >= lineHeight * 0.8f &&
            SUCCEEDED(owner_->DWrite()->CreateTextLayout(
                item.name.c_str(), static_cast<UINT32>(item.name.size()), fonts.item.Get(),
                labelWidth, labelHeight, &layout)) &&
            layout) {
            DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis;
            if (SUCCEEDED(owner_->DWrite()->CreateEllipsisTrimmingSign(fonts.item.Get(),
                                                                      ellipsis.GetAddressOf())) &&
                ellipsis) {
                layout->SetTrimming(&trimming, ellipsis.Get());
            } else {
                layout->SetTrimming(&trimming, nullptr);
            }
            ID2D1SolidColorBrush* textBrush = CachedBrush(target, theme.text);
            if (textBrush) {
                target->DrawTextLayout(D2D1::Point2F(labelLeft, labelTop), layout.Get(), textBrush);
            }
        }
    }

    if (dim && layer) target->PopLayer();

    if (selected) {
        ID2D1SolidColorBrush* accent = CachedBrush(target, theme.accent);
        if (accent)
            target->DrawRoundedRectangle(D2D1::RoundedRect(cell, radius, radius), accent, 1.0f);
    }
    if (flash > 0.01f) {
        ID2D1SolidColorBrush* flashBrush = CachedBrush(target, ColorWithAlpha(theme.accent, 0.7f * flash));
        if (flashBrush)
            target->DrawRoundedRectangle(D2D1::RoundedRect(cell, radius, radius), flashBrush, 2.0f);
    }
}

D2D1_RECT_F Grid::EmptyAddButtonRect() const {
    const float scale = owner_ ? owner_->Scale() : 1.0f;
    const float w = 168.0f * scale;
    const float h = 40.0f * scale;
    const float cx = (rect_.left + rect_.right) * 0.5f;
    const float cy = (rect_.top + rect_.bottom) * 0.5f - 6.0f * scale;
    return D2D1::RectF(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f);
}

void Grid::DrawEmptyState(ID2D1RenderTarget* target, const TextFormats& fonts) {
    if (!owner_) return;
    const Theme& theme = owner_->GetTheme();
    const float scale = owner_->Scale();
    const D2D1_RECT_F button = EmptyAddButtonRect();

    // A real button, so "add a shortcut" is not confused with "new category".
    if (auto accent = CachedBrush(target, theme.accent)) {
        target->FillRoundedRectangle(D2D1::RoundedRect(button, 9.0f * scale, 9.0f * scale),
                                     accent);
    }
    if (fonts.item) {
        auto onAccent = CachedBrush(target, theme.dark ? D2D1::ColorF(0.09f, 0.07f, 0.15f)
                                                       : D2D1::ColorF(1.0f, 1.0f, 1.0f));
        if (onAccent) {
            // ＋ 添加快捷方式
            const std::wstring label = L"\uff0b \u6dfb\u52a0\u5feb\u6377\u65b9\u5f0f";
            IDWriteTextFormat* centered = fonts.hint.Get();
            if (centered) {
                centered->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                centered->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                target->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()), centered, button,
                                  onAccent);
            }
        }
    }

    if (fonts.hint) {
        if (auto hint = CachedBrush(target, theme.textSecondary)) {
            // 也可以把文件或文件夹拖到这里
            const std::wstring text =
                L"\u4e5f\u53ef\u4ee5\u628a\u6587\u4ef6\u6216\u6587\u4ef6\u5939\u62d6\u5230"
                L"\u8fd9\u91cc";
            const D2D1_RECT_F line =
                D2D1::RectF(button.left - 40.0f * scale, button.bottom + 12.0f * scale,
                            button.right + 40.0f * scale, button.bottom + 34.0f * scale);
            IDWriteTextFormat* centered = fonts.hint.Get();
            if (centered) {
                centered->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                target->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), centered, line,
                                  hint);
            }
        }
    }
}

bool Grid::ScrollbarThumb(const Metrics& metrics, int itemCount, D2D1_RECT_F& track,
                          D2D1_RECT_F& thumb) const {
    const float scale = owner_ ? owner_->Scale() : 1.0f;
    if (scrollMax_ <= 0.5f || itemCount <= 1) return false;
    const float width = 6.0f * scale;
    track = D2D1::RectF(rect_.right - width - 3.0f * scale, rect_.top + 4.0f * scale,
                        rect_.right - 3.0f * scale, rect_.bottom - 4.0f * scale);
    const float trackHeight = track.bottom - track.top;
    const int rows = (itemCount + metrics.columns - 1) / std::max(1, metrics.columns);
    const float contentHeight = static_cast<float>(rows) * (metrics.cellH + metrics.gap) - metrics.gap;
    const float visible = rect_.bottom - rect_.top - 2.0f * metrics.pad;
    const float ratio = std::clamp(visible / std::max(1.0f, contentHeight), 0.02f, 1.0f);
    const float thumbHeight = std::max(24.0f * scale, trackHeight * ratio);
    const float position = scrollMax_ > 0.0f ? (scroll_ / scrollMax_) * (trackHeight - thumbHeight) : 0.0f;
    thumb = D2D1::RectF(track.left, track.top + position, track.right, track.top + position + thumbHeight);
    return true;
}

void Grid::DrawScrollbar(ID2D1RenderTarget* target, const Metrics& metrics, int itemCount) {
    // Always visible while the list overflows: a half-cut row with no scroll hint
    // reads as a layout bug rather than as more content below.
    if (!hoverInside_ && !scrollbarDragging_) {
        // Dim it, but keep it on screen.
    }
    D2D1_RECT_F track{};
    D2D1_RECT_F thumb{};
    if (!ScrollbarThumb(metrics, itemCount, track, thumb)) return;
    D2D1_COLOR_F color = owner_->GetTheme().scrollThumb;
    if (!hoverInside_ && !scrollbarDragging_) color.a *= 0.55f;
    ID2D1SolidColorBrush* brush = CachedBrush(target, color);
    const float radius = (thumb.right - thumb.left) * 0.5f;
    if (brush) target->FillRoundedRectangle(D2D1::RoundedRect(thumb, radius, radius), brush);
}

void Grid::Paint(ID2D1RenderTarget* target, const TextFormats& fonts, const std::vector<Item>& items) {
    if (!target || !owner_) return;
    const Metrics metrics = ComputeMetrics();
    UpdateScrollBounds(items, metrics);

    AdvanceSwitchFade();

    target->PushAxisAlignedClip(rect_, D2D1_ANTIALIAS_MODE_ALIASED);
    Microsoft::WRL::ComPtr<ID2D1Layer> switchLayer;
    if (switchAlpha_ < 0.999f && SUCCEEDED(target->CreateLayer(&switchLayer)) && switchLayer) {
        // Fades the whole list (cells, empty state, scrollbar) as one surface.
        const float rise = (1.0f - switchAlpha_) * 6.0f * metrics.cellW / 96.0f;
        const D2D1_LAYER_PARAMETERS params = D2D1::LayerParameters(
            D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
            D2D1::Matrix3x2F::Translation(0.0f, rise), switchAlpha_, nullptr,
            D2D1_LAYER_OPTIONS_NONE);
        target->PushLayer(params, switchLayer.Get());
    } else {
        switchLayer.Reset();
    }

    if (items.empty()) {
        DrawEmptyState(target, fonts);
    } else {
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            const Item& item = items[static_cast<size_t>(i)];
            const int slot = DisplaySlot(i);
            if (slot < 0) continue;  // being dragged

            const D2D1_POINT_2F targetPos = SlotTopLeft(slot, metrics);
            auto posIt = cellPos_.find(item.id);
            if (posIt == cellPos_.end()) {
                cellPos_[item.id] = targetPos;
                posIt = cellPos_.find(item.id);
            }
            const D2D1_RECT_F cell = D2D1::RectF(posIt->second.x, posIt->second.y,
                                                 posIt->second.x + metrics.cellW,
                                                 posIt->second.y + metrics.cellH);
            if (cell.bottom < rect_.top - metrics.cellH || cell.top > rect_.bottom + metrics.cellH) continue;

            // While a released card is still gliding in, its final cell stays empty
            // and the flight card is the only copy on screen.
            if (settling_ && item.id == settleItemId_) {
                knownItems_[item.id] = item;
                continue;
            }
            const float hoverAlpha = hoverAlpha_.count(item.id) ? hoverAlpha_[item.id] : 0.0f;
            const float flash = flash_.count(item.id) ? flash_[item.id] : 0.0f;
            const float contentAlpha = IsMissingItem(item) ? 0.4f : 1.0f;
            DrawCell(target, fonts, item, cell, contentAlpha, hoverAlpha, i == selected_, flash,
                     i == pressed_);
            knownItems_[item.id] = item;
        }

        for (const Ghost& ghost : ghosts_) {
            const D2D1_RECT_F cell = D2D1::RectF(ghost.x, ghost.y, ghost.x + metrics.cellW,
                                                 ghost.y + metrics.cellH);
            DrawCell(target, fonts, ghost.item, cell, ghost.alpha, 0.0f, false, 0.0f);
        }
    }

    // The dragged card rides above the grid: icon and name move together, with a
    // faint rounded ground and a soft shadow and nothing else.
    // Advance the release glide: pure function of elapsed time, ease-out over
    // 130 ms. The grid cell it belongs to is already committed and stays empty
    // until the card lands.
    if (settling_) {
        const int slot = std::clamp(settleSlot_, 0,
                                    std::max(0, static_cast<int>(items.size()) - 1));
        const D2D1_POINT_2F landing = SlotTopLeft(slot, metrics);
        const float elapsed = static_cast<float>(::GetTickCount64() - settleTick_) / 1000.0f;
        const float t = std::clamp(elapsed / 0.13f, 0.0f, 1.0f);
        const float k = 1.0f - (1.0f - t) * (1.0f - t);
        dragOrigin_.x = settleFrom_.x + (landing.x - settleFrom_.x) * k;
        dragOrigin_.y = settleFrom_.y + (landing.y - settleFrom_.y) * k;
        if (t >= 1.0f) {
            settling_ = false;
            settleItemId_.clear();
            cellPos_[items[static_cast<size_t>(slot)].id] = landing;
        } else if (owner_) {
            owner_->RequestAnimationFrame();
        }
    }

    const Item* flightItem = nullptr;
    if (dragging_ && dragIndex_ >= 0 && dragIndex_ < static_cast<int>(items.size())) {
        flightItem = &items[static_cast<size_t>(dragIndex_)];
    } else if (settling_ && !settleItemId_.empty()) {
        auto it = knownItems_.find(settleItemId_);
        if (it != knownItems_.end()) flightItem = &it->second;
    }
    if (flightItem) {
        const Item& item = *flightItem;
        const D2D1_RECT_F cell = D2D1::RectF(dragOrigin_.x, dragOrigin_.y,
                                             dragOrigin_.x + metrics.cellW,
                                             dragOrigin_.y + metrics.cellH);
        const float radius = 10.0f * owner_->Scale();

        if (auto shadow = CachedBrush(target, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.14f))) {
            const D2D1_RECT_F under = D2D1::RectF(cell.left + 1.0f, cell.top + 3.0f,
                                                  cell.right + 1.0f, cell.bottom + 3.5f);
            target->FillRoundedRectangle(D2D1::RoundedRect(under, radius, radius), shadow);
        }
        const D2D1_COLOR_F hoverBase = owner_->GetTheme().hover;
        const D2D1_COLOR_F groundColour =
            D2D1::ColorF(hoverBase.r, hoverBase.g, hoverBase.b, std::min(1.0f, hoverBase.a * 1.8f));
        if (auto ground = CachedBrush(target, groundColour)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(cell, radius, radius), ground);
        }
        DrawCell(target, fonts, item, cell, 1.0f, 0.0f, false, 0.0f);
    }
    if (switchLayer) target->PopLayer();
    target->PopAxisAlignedClip();

    // Decode a few pending icons per frame; cheap here, and it makes the next
    // category switch instant instead of stalling inside one paint.
    if (!warmQueue_.empty()) {
        for (int i = 0; i < 4 && !warmQueue_.empty(); ++i) {
            IconBitmapFor(warmQueue_.back(), target, false);
            warmQueue_.pop_back();
        }
        if (owner_) owner_->RequestAnimationFrame();
    }

    // External drop: a borderless rounded receive zone that fades in, with a hint
    // pill naming the category the files will land in.
    // The fade is a pure function of the clock, so it behaves the same whether or
    // not windows animations are enabled: about 120 ms in, 120 ms out.
    {
        const ULONGLONG now = ::GetTickCount64();
        const float window = 0.12f;
        if (externalHover_) {
            if (dropShownAt_ == 0) dropShownAt_ = now;
            dropHiddenAt_ = 0;
            dropAlpha_ = std::clamp(static_cast<float>(now - dropShownAt_) / 1000.0f / window,
                                    0.0f, 1.0f);
        } else {
            dropShownAt_ = 0;
            if (dropAlpha_ > 0.0f) {
                if (dropHiddenAt_ == 0) dropHiddenAt_ = now;
                dropAlpha_ = std::clamp(
                    1.0f - static_cast<float>(now - dropHiddenAt_) / 1000.0f / window, 0.0f, 1.0f);
            }
        }
        if (dropAlpha_ > 0.001f && dropAlpha_ < 0.999f && owner_) {
            owner_->RequestAnimationFrame();
        }
    }

    if (dropAlpha_ > 0.01f) {
        const float scale = owner_->Scale();
        const Theme& theme = owner_->GetTheme();
        const float inset = 12.0f * scale;
        const float radius = 12.0f * scale;
        const D2D1_RECT_F zone = D2D1::RectF(rect_.left + inset, rect_.top + inset,
                                             rect_.right - inset, rect_.bottom - inset);

        if (zone.right > zone.left + 8.0f && zone.bottom > zone.top + 8.0f) {
            if (auto tint = CachedBrush(target, ColorWithAlpha(theme.accent,
                                                               0.16f * dropAlpha_))) {
                target->FillRoundedRectangle(D2D1::RoundedRect(zone, radius, radius), tint);
            }

            if (!dropCategoryName_.empty() && fonts.item && fonts.caption) {
                // Pill: slightly opaque ground so the text reads on any wallpaper.
                const std::wstring hint = L"\u677e\u5f00\u4ee5\u6dfb\u52a0\u5230\u300c" +
                                          dropCategoryName_ + L"\u300d";
                Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
                if (SUCCEEDED(owner_->DWrite()->CreateTextLayout(
                        hint.c_str(), static_cast<UINT32>(hint.size()), fonts.caption.Get(),
                        600.0f * scale, 40.0f * scale, layout.GetAddressOf())) &&
                    layout) {
                    DWRITE_TEXT_METRICS textMetrics{};
                    layout->GetMetrics(&textMetrics);
                    const float padX = 12.0f * scale;
                    const float padY = 6.0f * scale;
                    const float pillW = textMetrics.width + padX * 2.0f;
                    const float pillH = textMetrics.height + padY * 2.0f;
                    const float cx = (zone.left + zone.right) * 0.5f;
                    const float bottom = zone.bottom - 10.0f * scale;
                    const D2D1_RECT_F pill = D2D1::RectF(cx - pillW * 0.5f, bottom - pillH,
                                                         cx + pillW * 0.5f, bottom);
                    const float pillRadius = pillH * 0.5f;

                    if (auto ground = CachedBrush(
                            target, ColorWithAlpha(theme.menuFill, 0.94f * dropAlpha_))) {
                        target->FillRoundedRectangle(
                            D2D1::RoundedRect(pill, pillRadius, pillRadius), ground);
                    }
                    if (auto edge = CachedBrush(
                            target, ColorWithAlpha(theme.menuBorder, 0.9f * dropAlpha_))) {
                        target->DrawRoundedRectangle(
                            D2D1::RoundedRect(pill, pillRadius, pillRadius), edge, 1.0f);
                    }
                    if (auto text = CachedBrush(target, ColorWithAlpha(theme.text,
                                                                       dropAlpha_))) {
                        layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                        target->DrawTextW(hint.c_str(), static_cast<UINT32>(hint.size()),
                                          fonts.caption.Get(),
                                          D2D1::RectF(pill.left + padX, pill.top, pill.right - padX,
                                                      pill.bottom),
                                          text);
                    }
                }
            }
        }
    }

    DrawScrollbar(target, metrics, static_cast<int>(items.size()));
}

void Grid::AdvanceSwitchFade() {
    if (!switchFading_) return;
    const float elapsed = static_cast<float>(::GetTickCount64() - switchTick_) / 1000.0f;
    const float duration = switchQuick_ ? 0.08f : 0.16f;
    const float base = switchQuick_ ? 0.55f : 0.22f;
    const float t = std::clamp(elapsed / duration, 0.0f, 1.0f);
    switchAlpha_ = base + (1.0f - base) * (1.0f - (1.0f - t) * (1.0f - t));  // ease-out
    if (t >= 1.0f) {
        switchAlpha_ = 1.0f;
        switchFading_ = false;
    } else if (owner_) {
        owner_->RequestAnimationFrame();
    }
}

bool Grid::Animate(float dtSeconds, const std::vector<Item>& items) {
    AdvanceSwitchFade();
    bool active = false;

    // Release: the order is already committed, so this only glides the floating
    // card into the slot it now occupies. Driven by the clock in Paint(), which
    // makes it independent of whether the animation timer happens to be running.
    if (settling_) active = true;

    // External-drop zone keeps the animation loop alive while it is fading.
    const float dropTarget = externalHover_ ? 1.0f : 0.0f;
    if (std::fabs(dropAlpha_ - dropTarget) > 0.001f) active = true;
    if (std::fabs(dropAlpha_ - dropTarget) > 0.01f) {
        dropAlpha_ = Ease(dropAlpha_, dropTarget, dtSeconds, 0.030f);
        active = true;
    } else if (dropAlpha_ != dropTarget) {
        dropAlpha_ = dropTarget;
        active = true;
    }
    if (std::fabs(scrollTarget_ - scroll_) > 0.5f) {
        scroll_ = Ease(scroll_, scrollTarget_, dtSeconds, 0.05f);
        active = true;
    } else if (scroll_ != scrollTarget_) {
        scroll_ = scrollTarget_;
    }

    const Metrics metrics = ComputeMetrics();
    const int count = static_cast<int>(items.size());
    for (int i = 0; i < count; ++i) {
        const Item& item = items[static_cast<size_t>(i)];
        const int slot = DisplaySlot(i);
        const D2D1_POINT_2F targetPos = slot >= 0 ? SlotTopLeft(slot, metrics) : D2D1::Point2F();
        auto posIt = cellPos_.find(item.id);
        if (posIt == cellPos_.end()) {
            cellPos_[item.id] = targetPos;
        } else if (slot >= 0) {
            if (std::fabs(posIt->second.x - targetPos.x) > 0.5f ||
                std::fabs(posIt->second.y - targetPos.y) > 0.5f) {
                posIt->second.x = Ease(posIt->second.x, targetPos.x, dtSeconds, 0.045f);
                posIt->second.y = Ease(posIt->second.y, targetPos.y, dtSeconds, 0.045f);
                active = true;
            } else {
                posIt->second = targetPos;
            }
        }

        const float hoverTarget = (i == hover_) ? 1.0f : 0.0f;
        float& alpha = hoverAlpha_[item.id];
        if (std::fabs(alpha - hoverTarget) > 0.01f) {
            alpha = Ease(alpha, hoverTarget, dtSeconds, 0.045f);
            active = true;
        } else {
            alpha = hoverTarget;
        }

        auto flashIt = flash_.find(item.id);
        if (flashIt != flash_.end() && flashIt->second > 0.0f) {
            flashIt->second = std::max(0.0f, flashIt->second - dtSeconds / 0.5f);
            active = true;
        }
    }

    // Removed cells fade out (and drift a touch toward the gap) before leaving.
    if (!ghosts_.empty()) {
        for (Ghost& ghost : ghosts_) {
            ghost.alpha = std::max(0.0f, ghost.alpha - dtSeconds / 0.16f);
            ghost.y = Ease(ghost.y, ghost.y - 6.0f, dtSeconds, 0.10f);
        }
        ghosts_.erase(std::remove_if(ghosts_.begin(), ghosts_.end(),
                                     [](const Ghost& ghost) { return ghost.alpha <= 0.01f; }),
                      ghosts_.end());
        active = true;
    }
    return active;
}

void Grid::OnMouseMove(POINT clientPt, const std::vector<Item>& items) {
    const bool inside = static_cast<float>(clientPt.x) >= rect_.left - 40.0f &&
                        static_cast<float>(clientPt.x) <= rect_.right + 40.0f &&
                        static_cast<float>(clientPt.y) >= rect_.top &&
                        static_cast<float>(clientPt.y) <= rect_.bottom;
    hoverInside_ = PointInRectF(rect_, clientPt);

    if (scrollbarDragging_) {
        const Metrics metrics = ComputeMetrics();
        D2D1_RECT_F track{};
        D2D1_RECT_F thumb{};
        if (ScrollbarThumb(metrics, static_cast<int>(items.size()), track, thumb)) {
            const float trackHeight = track.bottom - track.top;
            const float thumbHeight = thumb.bottom - thumb.top;
            const float usable = std::max(1.0f, trackHeight - thumbHeight);
            const float position = std::clamp(static_cast<float>(clientPt.y) - track.top - scrollbarGrab_,
                                              0.0f, usable);
            scroll_ = scrollTarget_ = (position / usable) * scrollMax_;
            if (owner_) owner_->Repaint();
        }
        return;
    }

    if (pressing_ && !dragging_ && pressed_ >= 0) {
        const int dx = std::abs(clientPt.x - pressPoint_.x);
        const int dy = std::abs(clientPt.y - pressPoint_.y);
        if (dx > ::GetSystemMetrics(SM_CXDRAG) || dy > ::GetSystemMetrics(SM_CYDRAG)) {
            // Grabbing again immediately: end the previous hand-off at once so the
            // new drag starts from the tile under the cursor.
            settling_ = false;
            settleItemId_.clear();
            selected_ = -1;  // a drag is not a selection
            dragging_ = true;
            dragIndex_ = pressed_;
            insertIndex_ = dragIndex_;
            dragOrigin_ = D2D1::Point2F(static_cast<float>(clientPt.x) - dragOffset_.x,
                                        static_cast<float>(clientPt.y) - dragOffset_.y);
            if (owner_) owner_->RequestAnimationFrame();
        }
    }

    if (dragging_) {
        dragOrigin_ = D2D1::Point2F(static_cast<float>(clientPt.x) - dragOffset_.x,
                                    static_cast<float>(clientPt.y) - dragOffset_.y);
        const int insert = ComputeInsertIndex(clientPt, items);
        if (insert != insertIndex_) {
            insertIndex_ = insert;
            if (owner_) owner_->RequestAnimationFrame();
        }
        if (owner_) owner_->NotifyItemDragMove(clientPt);
        hover_ = -1;
        if (owner_) owner_->Repaint();
        return;
    }

    const int hit = inside ? HitTestIndex(clientPt, items) : -1;
    hoverPoint_ = D2D1::Point2F(static_cast<float>(clientPt.x), static_cast<float>(clientPt.y));
    if (hit != hover_) {
        hover_ = hit;
        if (owner_) owner_->RequestAnimationFrame();
    } else if (hit >= 0 && owner_) {
        // The glass highlight follows the pointer inside the same tile.
        owner_->Repaint();
    }
    const bool scrollbarNow = hoverInside_ && scrollMax_ > 0.5f;
    if (scrollbarNow != scrollbarHover_) {
        scrollbarHover_ = scrollbarNow;
        if (owner_) owner_->Repaint();
    }
}

void Grid::OnMouseLeave() {
    bool changed = false;
    if (hover_ != -1) {
        hover_ = -1;
        changed = true;
    }
    if (hoverInside_) {
        hoverInside_ = false;
        changed = true;
    }
    if (scrollbarHover_) {
        scrollbarHover_ = false;
        changed = true;
    }
    if (changed && owner_) owner_->RequestAnimationFrame();
}

bool Grid::OnLeftButtonDown(POINT clientPt, const std::vector<Item>& items) {
    if (!PointInRectF(rect_, clientPt)) return false;

    // Same guard as the sidebar: a press without capture is a stale interaction.
    if (owner_ && ::GetCapture() != owner_->Handle()) {
        pressing_ = false;
        dragging_ = false;
        settling_ = false;
        settleItemId_.clear();
        scrollbarDragging_ = false;
        dragIndex_ = -1;
        pressed_ = -1;
    }

    const Metrics metrics = ComputeMetrics();
    D2D1_RECT_F track{};
    D2D1_RECT_F thumb{};
    if (ScrollbarThumb(metrics, static_cast<int>(items.size()), track, thumb) &&
        PointInRectF(thumb, clientPt)) {
        scrollbarDragging_ = true;
        scrollbarGrab_ = static_cast<float>(clientPt.y) - thumb.top;
        ::SetCapture(owner_->Handle());
        return true;
    }

    const int index = HitTestIndex(clientPt, items);
    if (index < 0) {
        const D2D1_RECT_F add = EmptyAddButtonRect();
        const float scale = owner_ ? owner_->Scale() : 1.0f;
        const bool inButton = static_cast<float>(clientPt.x) >= add.left &&
                              static_cast<float>(clientPt.x) <= add.right &&
                              static_cast<float>(clientPt.y) >= add.top &&
                              static_cast<float>(clientPt.y) <= add.bottom;
        if (items.empty() && inButton) {
            if (owner_) {
                POINT screenPt = clientPt;
                ::ClientToScreen(owner_->Handle(), &screenPt);
                owner_->ShowGridMenu(screenPt);
            }
            return true;
        }
        selected_ = -1;
        if (owner_) owner_->Repaint();
        (void)scale;
        return false;
    }

    pressed_ = index;
    pressing_ = true;
    pressPoint_ = clientPt;
    const auto posIt = cellPos_.find(items[static_cast<size_t>(index)].id);
    const D2D1_POINT_2F cellPos = (posIt != cellPos_.end()) ? posIt->second : SlotTopLeft(index, metrics);
    dragOffset_ = D2D1::Point2F(static_cast<float>(clientPt.x) - cellPos.x,
                                static_cast<float>(clientPt.y) - cellPos.y);
    ::SetCapture(owner_->Handle());
    return true;
}

bool Grid::OnLeftButtonUp(POINT clientPt, const std::vector<Item>& items) {
    if (scrollbarDragging_) {
        scrollbarDragging_ = false;
        if (::GetCapture() == owner_->Handle()) ::ReleaseCapture();
        return true;
    }
    if (!pressing_ && !dragging_) return false;

    const bool wasDragging = dragging_;
    const int dragIndex = dragIndex_;
    const int dropSlot = insertIndex_;
    const int pressed = pressed_;
    const D2D1_POINT_2F dragOrigin = dragOrigin_;
    const std::wstring movingId =
        dragIndex >= 0 && dragIndex < static_cast<int>(items.size())
            ? items[static_cast<size_t>(dragIndex)].id
            : std::wstring();

    // Finish the interaction BEFORE releasing capture. ReleaseCapture sends
    // WM_CAPTURECHANGED synchronously; the window handler must see an already
    // finished drag instead of cancelling the very drop being committed.
    pressing_ = false;
    dragging_ = false;
    dragIndex_ = -1;
    pressed_ = -1;
    insertIndex_ = 0;
    if (::GetCapture() == owner_->Handle()) ::ReleaseCapture();

    if (wasDragging && dragIndex >= 0 && owner_) {
        owner_->ClearItemDropHighlight();
        const int category = owner_->SidebarHitTest(clientPt);
        const bool inGrid = PointInRectF(rect_, clientPt);
        if (category >= 0) {
            // Dropping on the category it already belongs to is a cancel.
            if (category != owner_->CurrentCategoryIndex()) {
                owner_->DropItemOnCategory(dragIndex, category);
            }
        } else if (inGrid && dropSlot >= 0 && dropSlot < static_cast<int>(items.size())) {
            // A valid grid slot commits the order right away so a second drag can
            // start on the tile the user is looking at; the animation only finishes
            // the picture. Preview, cursor and this commit all read the same rect.
            owner_->MoveItemWithinCurrent(dragIndex, dropSlot);
            const bool animate = owner_->AnimationsEnabled();
            if (animate && !movingId.empty()) {
                settleItemId_ = movingId;
                settleSlot_ = dropSlot;
                settleFrom_ = dragOrigin;
                settling_ = true;
                settleTick_ = ::GetTickCount64();
                owner_->RequestAnimationFrame();
            } else {
                settling_ = false;
                settleItemId_.clear();
            }
        } else {
            // Released outside every valid target: snap back and keep the order.
            settling_ = false;
            settleItemId_.clear();
        }
    } else if (!wasDragging && pressed >= 0 && owner_) {
        const int hit = HitTestIndex(clientPt, items);
        if (hit == pressed) {
            selected_ = hit;
            owner_->LaunchItemAt(hit);
        }
    }
    if (owner_) owner_->Repaint();
    return true;
}

bool Grid::OnRightButtonDown(POINT clientPt, const std::vector<Item>& items) {
    if (!PointInRectF(rect_, clientPt)) return false;
    POINT screenPt = clientPt;
    ::ClientToScreen(owner_->Handle(), &screenPt);
    const int index = HitTestIndex(clientPt, items);
    if (index >= 0) {
        // Right-clicking must not leave a selection frame behind (只看菜单).
        selected_ = -1;
        owner_->Repaint();
        owner_->ShowItemMenu(index, screenPt);
    } else {
        owner_->ShowGridMenu(screenPt);
    }
    return true;
}

bool Grid::OnMouseWheel(POINT clientPt, int delta, const std::vector<Item>& items) {
    if (!PointInRectF(rect_, clientPt)) return false;
    (void)items;
    const float step = 60.0f * owner_->Scale();
    scrollTarget_ -= static_cast<float>(delta) / WHEEL_DELTA * step;
    scrollTarget_ = std::clamp(scrollTarget_, 0.0f, scrollMax_);
    owner_->RequestAnimationFrame();
    return true;
}

bool Grid::OnKeyDown(WPARAM key, bool ctrl, bool shift, const std::vector<Item>& items) {
    const int count = static_cast<int>(items.size());
    if (count == 0) return false;
    const Metrics metrics = ComputeMetrics();
    const int columns = std::max(1, metrics.columns);

    bool handled = true;
    switch (key) {
    case VK_LEFT:
        selected_ = selected_ < 0 ? 0 : std::max(0, selected_ - 1);
        break;
    case VK_RIGHT:
        selected_ = selected_ < 0 ? 0 : std::min(count - 1, selected_ + 1);
        break;
    case VK_UP:
        selected_ = selected_ < 0 ? 0 : std::max(0, selected_ - columns);
        break;
    case VK_DOWN:
        selected_ = selected_ < 0 ? 0 : std::min(count - 1, selected_ + columns);
        break;
    case VK_HOME:
        selected_ = 0;
        break;
    case VK_END:
        selected_ = count - 1;
        break;
    case VK_PRIOR:
        selected_ = selected_ < 0 ? 0 : std::max(0, selected_ - columns * 3);
        break;
    case VK_NEXT:
        selected_ = selected_ < 0 ? 0 : std::min(count - 1, selected_ + columns * 3);
        break;
    case VK_RETURN:
        if (selected_ >= 0) owner_->LaunchItemAt(selected_);
        else selected_ = 0;
        break;
    case VK_F2:
        if (selected_ >= 0) owner_->BeginRenameItem(selected_);
        break;
    case VK_DELETE:
        if (selected_ >= 0) {
            const int index = selected_;
            owner_->DeleteItemAt(index);
            selected_ = std::min(index, static_cast<int>(items.size()) - 1);
        }
        break;
    default:
        handled = false;
        break;
    }
    (void)ctrl;
    (void)shift;
    if (handled) {
        EnsureSelectionVisible(items);
        owner_->Repaint();
    }
    return handled;
}

void Grid::EnsureSelectionVisible(const std::vector<Item>& items) {
    if (selected_ < 0 || selected_ >= static_cast<int>(items.size())) return;
    const Metrics metrics = ComputeMetrics();
    UpdateScrollBounds(items, metrics);
    const int row = selected_ / std::max(1, metrics.columns);
    const float top = static_cast<float>(row) * (metrics.cellH + metrics.gap);
    const float bottom = top + metrics.cellH;
    const float viewHeight = rect_.bottom - rect_.top - 2.0f * metrics.pad;
    if (top < scroll_) scrollTarget_ = top;
    else if (bottom > scroll_ + viewHeight) scrollTarget_ = bottom - viewHeight;
    scrollTarget_ = std::clamp(scrollTarget_, 0.0f, scrollMax_);
    owner_->RequestAnimationFrame();
}

void Grid::SetExternalDropHover(bool hover, const std::wstring& categoryName) {
    dropCategoryName_ = categoryName;
    if (externalHover_ == hover) {
        // Same zone: keep the alpha, but the name may have changed.
        if (owner_) owner_->Repaint();
        return;
    }
    externalHover_ = hover;
    if (hover) {
        dropShownAt_ = 0;
    } else {
        dropHiddenAt_ = 0;
    }
    if (owner_) {
        owner_->RequestAnimationFrame();
        owner_->Repaint();
    }
}

void Grid::FlashItem(const std::wstring& itemId) {
    flash_[itemId] = 1.0f;
    if (owner_) owner_->RequestAnimationFrame();
}

void Grid::InvalidateIcon(const std::wstring& itemId) {
    if (itemId.empty()) return;
    const std::wstring prefix = itemId + L"@";
    for (auto it = iconBitmaps_.begin(); it != iconBitmaps_.end();) {
        it = (it->first.rfind(prefix, 0) == 0) ? iconBitmaps_.erase(it) : std::next(it);
    }
    for (auto it = warmQueue_.begin(); it != warmQueue_.end();) {
        it = (it->id == itemId) ? warmQueue_.erase(it) : std::next(it);
    }
    missingCache_.erase(itemId);
}

void Grid::CancelDrag() {
    if (!pressing_ && !dragging_ && !settling_ && !scrollbarDragging_) return;
    // Clear our own state first: releasing capture re-enters through
    // WM_CAPTURECHANGED, and that handler must find nothing left to cancel.
    pressing_ = false;
    dragging_ = false;
    settling_ = false;
    settleItemId_.clear();
    scrollbarDragging_ = false;
    dragIndex_ = -1;
    insertIndex_ = 0;
    pressed_ = -1;
    if (owner_) owner_->ClearItemDropHighlight();
    if (::GetCapture() == owner_->Handle()) ::ReleaseCapture();
    if (owner_) owner_->Repaint();
}

RECT Grid::NameRect(int index, const std::vector<Item>& items) const {
    if (index < 0 || index >= static_cast<int>(items.size())) return RECT{};
    const Metrics metrics = ComputeMetrics();
    D2D1_POINT_2F pos{};
    const auto posIt = cellPos_.find(items[static_cast<size_t>(index)].id);
    pos = (posIt != cellPos_.end()) ? posIt->second : SlotTopLeft(index, metrics);
    const float scale = owner_ ? owner_->Scale() : 1.0f;

    RECT rect{};
    rect.left = static_cast<LONG>(pos.x + 4.0f * scale);
    rect.right = static_cast<LONG>(pos.x + metrics.cellW - 4.0f * scale);
    rect.top = static_cast<LONG>(pos.y + kIconTop * scale + metrics.iconSize + kLabelGap * scale);
    rect.bottom = static_cast<LONG>(rect.top + 20.0f * scale);
    return rect;
}

} // namespace tb
