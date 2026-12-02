#pragma once
#include "Types.h"

#include <functional>
#include <string>
#include <vector>

namespace tb {

// In-memory categories + items and every mutation the UI can perform.
// The model never touches the disk; it only announces "changed" so that the
// owner can schedule a save and repaint.
class Model {
public:
    using ChangeFn = std::function<void()>;

    Model();

    void SetChangeHandler(ChangeFn fn);
    void NotifyChanged();

    std::vector<Category>& Categories() { return categories_; }
    const std::vector<Category>& Categories() const { return categories_; }
    Settings& GetSettings() { return settings_; }
    const Settings& GetSettings() const { return settings_; }

    void Reset();
    void EnsureDefaultCategory();
    void NormalizeAfterLoad();   // default category + valid lastCategoryId + counters
    void RecomputeCounters();

    Category* FindCategory(const std::wstring& id);
    int CategoryIndex(const std::wstring& id) const;
    Category* FindCategoryOfItem(const std::wstring& itemId, Item** outItem, int* outCategoryIndex);

    // Reserves the next item id (used before a background import finishes).
    std::wstring TakeItemId();
    std::wstring CreateCategory(const std::wstring& name, int index = -1);
    bool RenameCategory(const std::wstring& id, const std::wstring& name);
    bool DeleteCategory(const std::wstring& id);
    bool MoveCategory(int from, int to);

    int InsertItem(const std::wstring& categoryId, Item item, int index = -1);
    // Appends a whole batch with a single change notification (bulk import).
    // Items that already exist in the category (same target) are skipped.
    int InsertItems(const std::wstring& categoryId, const std::vector<Item>& items);
    int IndexOfTarget(const std::wstring& categoryId, const std::wstring& target) const;
    bool RemoveItem(const std::wstring& categoryId, const std::wstring& itemId);
    Item* FindItem(const std::wstring& categoryId, const std::wstring& itemId);
    bool RenameItem(const std::wstring& categoryId, const std::wstring& itemId, const std::wstring& name);
    // Replaces the editable fields of an item (name/target/args/workDir/icon/admin).
    bool UpdateItem(const std::wstring& categoryId, const std::wstring& itemId, const Item& values);
    bool MoveItemToCategory(const std::wstring& fromCategoryId, const std::wstring& itemId,
                            const std::wstring& toCategoryId, int toIndex = -1);
    bool MoveItemWithin(const std::wstring& categoryId, int from, int to);

    size_t TotalItemCount() const;

private:
    std::wstring AllocCategoryId();
    std::wstring AllocItemId();

    std::vector<Category> categories_;
    Settings settings_;
    ChangeFn change_;
};

} // namespace tb
