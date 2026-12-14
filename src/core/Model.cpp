#include "Model.h"

#include <windows.h>
#include <winnls.h>

#include <algorithm>
#include <cwchar>

namespace tb {
namespace {

// Case-insensitive path comparison, used for duplicate detection (F-09).
bool SameTarget(const std::wstring& a, const std::wstring& b) {
    if (a.empty() || b.empty()) return false;
    return ::CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()),
                                  b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

int ClampIndex(int index, size_t size) {
    if (index < 0) return static_cast<int>(size);
    if (index > static_cast<int>(size)) return static_cast<int>(size);
    return index;
}

} // namespace

Model::Model() = default;

void Model::SetChangeHandler(ChangeFn fn) { change_ = std::move(fn); }

void Model::NotifyChanged() {
    if (change_) change_();
}

void Model::Reset() {
    categories_.clear();
    settings_ = Settings{};
}

void Model::EnsureDefaultCategory() {
    if (categories_.empty()) {
        Category c;
        c.id = AllocCategoryId();
        c.name = L"\u5e38\u7528"; // 常用
        categories_.push_back(std::move(c));
    }
}

void Model::NormalizeAfterLoad() {
    EnsureDefaultCategory();
    RecomputeCounters();

    if (settings_.lastCategoryId.empty() || FindCategory(settings_.lastCategoryId) == nullptr) {
        settings_.lastCategoryId = categories_.front().id;
    }
    for (auto& c : categories_) {
        if (c.name.empty()) c.name = L"\u672a\u547d\u540d"; // 未命名
        for (auto& it : c.items) {
            if (it.name.empty()) it.name = L"\u672a\u547d\u540d";
            if (it.kind != kKindLink) it.kind = kKindPath;
        }
    }
}

void Model::RecomputeCounters() {
    int maxCat = 0;
    int maxItem = 0;
    auto scan = [](const std::wstring& id, int& maxValue) {
        if (id.size() < 2) return;
        int value = 0;
        for (size_t i = 1; i < id.size(); ++i) {
            if (id[i] < L'0' || id[i] > L'9') { value = 0; return; }
            value = value * 10 + (id[i] - L'0');
            if (value > 100000000) { value = 0; return; }
        }
        maxValue = std::max(maxValue, value);
    };
    for (const auto& c : categories_) {
        scan(c.id, maxCat);
        for (const auto& it : c.items) scan(it.id, maxItem);
    }
    settings_.nextCategoryId = std::max(settings_.nextCategoryId, maxCat + 1);
    settings_.nextItemId = std::max(settings_.nextItemId, maxItem + 1);
}

std::wstring Model::AllocCategoryId() {
    wchar_t buf[32] = {};
    ::swprintf(buf, 32, L"c%d", settings_.nextCategoryId++);
    return buf;
}

std::wstring Model::AllocItemId() {
    wchar_t buf[32] = {};
    ::swprintf(buf, 32, L"i%d", settings_.nextItemId++);
    return buf;
}

Category* Model::FindCategory(const std::wstring& id) {
    for (auto& c : categories_)
        if (c.id == id) return &c;
    return nullptr;
}

int Model::CategoryIndex(const std::wstring& id) const {
    for (size_t i = 0; i < categories_.size(); ++i)
        if (categories_[i].id == id) return static_cast<int>(i);
    return -1;
}

Category* Model::FindCategoryOfItem(const std::wstring& itemId, Item** outItem, int* outCategoryIndex) {
    for (size_t ci = 0; ci < categories_.size(); ++ci) {
        auto& c = categories_[ci];
        for (auto& it : c.items) {
            if (it.id == itemId) {
                if (outItem) *outItem = &it;
                if (outCategoryIndex) *outCategoryIndex = static_cast<int>(ci);
                return &c;
            }
        }
    }
    if (outItem) *outItem = nullptr;
    if (outCategoryIndex) *outCategoryIndex = -1;
    return nullptr;
}

std::wstring Model::TakeItemId() { return AllocItemId(); }

std::wstring Model::CreateCategory(const std::wstring& name, int index) {
    Category c;
    c.id = AllocCategoryId();
    c.name = name;
    const int at = ClampIndex(index, categories_.size());
    categories_.insert(categories_.begin() + at, std::move(c));
    NotifyChanged();
    return categories_[static_cast<size_t>(at)].id;
}

bool Model::RenameCategory(const std::wstring& id, const std::wstring& name) {
    Category* c = FindCategory(id);
    if (!c || name.empty()) return false;
    std::wstring trimmed = name.substr(0, std::min(name.size(), kMaxCategoryNameLen));
    if (c->name == trimmed) return false;
    c->name = trimmed;
    NotifyChanged();
    return true;
}

bool Model::DeleteCategory(const std::wstring& id) {
    if (categories_.size() <= 1) return false;
    const int index = CategoryIndex(id);
    if (index < 0) return false;
    categories_.erase(categories_.begin() + index);
    if (settings_.lastCategoryId == id) {
        const int next = std::min(index, static_cast<int>(categories_.size()) - 1);
        settings_.lastCategoryId = categories_[static_cast<size_t>(next)].id;
    }
    NotifyChanged();
    return true;
}

bool Model::MoveCategory(int from, int to) {
    const int count = static_cast<int>(categories_.size());
    if (from < 0 || from >= count) return false;
    to = std::clamp(to, 0, count - 1);
    if (from == to) return false;
    Category moved = std::move(categories_[static_cast<size_t>(from)]);
    categories_.erase(categories_.begin() + from);
    categories_.insert(categories_.begin() + to, std::move(moved));
    NotifyChanged();
    return true;
}

int Model::InsertItem(const std::wstring& categoryId, Item item, int index) {
    Category* c = FindCategory(categoryId);
    if (!c) return -1;
    if (item.id.empty()) item.id = AllocItemId();
    const int at = ClampIndex(index, c->items.size());
    c->items.insert(c->items.begin() + at, std::move(item));
    NotifyChanged();
    return at;
}

int Model::InsertItems(const std::wstring& categoryId, const std::vector<Item>& items) {
    Category* c = FindCategory(categoryId);
    if (!c) return 0;

    int added = 0;
    for (const Item& source : items) {
        Item item = source;
        // A .lnk may have no filesystem target (store apps, shell links); its
        // persisted private copy is the identity. Only path entries need a target.
        if (item.target.empty() && item.kind != kKindLink) continue;
        bool duplicate = false;
        if (!item.target.empty()) {
            for (const auto& existing : c->items) {
                if (SameTarget(existing.target, item.target)) {
                    duplicate = true;
                    break;
                }
            }
        }
        if (duplicate) continue;
        if (item.id.empty()) item.id = AllocItemId();
        c->items.push_back(std::move(item));
        ++added;
    }
    // One notification for the whole batch: the caller saves and repaints once.
    if (added > 0) NotifyChanged();
    return added;
}

int Model::IndexOfTarget(const std::wstring& categoryId, const std::wstring& target) const {
    if (target.empty()) return -1;
    for (const auto& c : categories_) {
        if (c.id != categoryId) continue;
        for (size_t i = 0; i < c.items.size(); ++i)
            if (SameTarget(c.items[i].target, target)) return static_cast<int>(i);
        return -1;
    }
    return -1;
}

bool Model::RemoveItem(const std::wstring& categoryId, const std::wstring& itemId) {
    Category* c = FindCategory(categoryId);
    if (!c) return false;
    for (size_t i = 0; i < c->items.size(); ++i) {
        if (c->items[i].id == itemId) {
            c->items.erase(c->items.begin() + static_cast<ptrdiff_t>(i));
            NotifyChanged();
            return true;
        }
    }
    return false;
}

Item* Model::FindItem(const std::wstring& categoryId, const std::wstring& itemId) {
    Category* c = FindCategory(categoryId);
    if (!c) return nullptr;
    for (auto& it : c->items)
        if (it.id == itemId) return &it;
    return nullptr;
}

bool Model::RenameItem(const std::wstring& categoryId, const std::wstring& itemId, const std::wstring& name) {
    Item* it = FindItem(categoryId, itemId);
    if (!it || name.empty()) return false;
    std::wstring trimmed = name.substr(0, std::min(name.size(), kMaxItemNameLen));
    if (it->name == trimmed) return false;
    it->name = trimmed;
    NotifyChanged();
    return true;
}

bool Model::UpdateItem(const std::wstring& categoryId, const std::wstring& itemId, const Item& values) {
    Item* item = FindItem(categoryId, itemId);
    if (!item || values.name.empty()) return false;
    item->name = values.name.substr(0, std::min(values.name.size(), kMaxItemNameLen));
    item->target = values.target;
    item->workDir = values.workDir;
    item->args = values.args;
    item->iconPath = values.iconPath;
    item->runAsAdmin = values.runAsAdmin;
    NotifyChanged();
    return true;
}

bool Model::MoveItemToCategory(const std::wstring& fromCategoryId, const std::wstring& itemId,
                               const std::wstring& toCategoryId, int toIndex) {
    Category* from = FindCategory(fromCategoryId);
    Category* to = FindCategory(toCategoryId);
    if (!from || !to) return false;
    int found = -1;
    for (size_t i = 0; i < from->items.size(); ++i)
        if (from->items[i].id == itemId) { found = static_cast<int>(i); break; }
    if (found < 0) return false;

    Item moved = from->items[static_cast<size_t>(found)];
    if (from == to) {
        const int at = ClampIndex(toIndex, to->items.size() - 1);
        to->items.erase(to->items.begin() + found);
        to->items.insert(to->items.begin() + std::min(at, static_cast<int>(to->items.size())), moved);
    } else {
        from->items.erase(from->items.begin() + found);
        const int at = ClampIndex(toIndex, to->items.size());
        to->items.insert(to->items.begin() + at, moved);
    }
    NotifyChanged();
    return true;
}

bool Model::MoveItemWithin(const std::wstring& categoryId, int from, int to) {
    Category* c = FindCategory(categoryId);
    if (!c) return false;
    const int count = static_cast<int>(c->items.size());
    if (from < 0 || from >= count) return false;
    to = std::clamp(to, 0, count - 1);
    if (from == to) return false;
    Item moved = c->items[static_cast<size_t>(from)];
    c->items.erase(c->items.begin() + from);
    c->items.insert(c->items.begin() + to, moved);
    NotifyChanged();
    return true;
}

size_t Model::TotalItemCount() const {
    size_t n = 0;
    for (const auto& c : categories_) n += c.items.size();
    return n;
}

} // namespace tb
