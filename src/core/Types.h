#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace tb {

// kind values stored in data.json (see 6.2)
inline constexpr const wchar_t* kKindLink = L"link";
inline constexpr const wchar_t* kKindPath = L"path";

// One entry in the grid. Array order inside a category is the display order.
struct Item {
    std::wstring id;      // "i<N>"
    std::wstring name;    // display name only, never the file on disk
    std::wstring kind;    // kKindLink | kKindPath
    std::wstring target;  // resolved path; may be empty for store apps / protocols
    std::int64_t addedAt = 0;

    // Optional per-item launch settings (edited in the "编辑快捷方式" dialog).
    std::wstring workDir;   // path-kind only; empty = inherit
    std::wstring args;      // path-kind only
    std::wstring iconPath;  // user-picked .ico/.exe/.dll/.png overriding the shell icon
    bool runAsAdmin = false;

    bool IsLink() const { return kind == kKindLink; }
};

struct Category {
    std::wstring id;    // "c<N>"
    std::wstring name;
    std::vector<Item> items;
};

// Persisted settings block (6.2). nextCategoryId / nextItemId are extra,
// additive fields that keep ids unique and non-reused across deletions.

// Shortcut icon size tiers. The values are an implementation detail; the
// on-disk names are "small" / "standard" / "large" (see Store).
enum class ShortcutIconSize { Small = 0, Standard = 1, Large = 2 };
inline constexpr ShortcutIconSize kDefaultShortcutIconSize = ShortcutIconSize::Standard;

// The single source of truth for the three tiers: icon box and grid cell size
// in device-independent pixels. Grid layout, MainWindow::DisplayIconSize() and
// the icon cache bucket all derive from this table.
struct ShortcutIconMetrics {
    float iconDip;
    float cellDip;
};
constexpr ShortcutIconMetrics ShortcutIconMetricsFor(ShortcutIconSize size) {
    switch (size) {
    case ShortcutIconSize::Small: return {32.0f, 80.0f};
    case ShortcutIconSize::Large: return {64.0f, 112.0f};
    case ShortcutIconSize::Standard:
    default: return {48.0f, 96.0f};
    }
}

// Pixel-size buckets for decoded shortcut icons. Chosen from the tier's DIP
// size times the display scale, rounding up to the next bucket so the bitmap is
// never upscaled on screen. Examples: large at 150% -> 96 px, large at 200% ->
// 128 px; small at 100% -> 32 px and at 125% -> 40 px.
inline constexpr int kShortcutIconBuckets[] = {32, 40, 48, 64, 96, 128, 256};
constexpr int ShortcutIconBucketFor(ShortcutIconSize size, float scale) {
    if (!(scale > 0.0f)) scale = 1.0f;
    const int target = static_cast<int>(ShortcutIconMetricsFor(size).iconDip * scale + 0.5f);
    for (int bucket : kShortcutIconBuckets) {
        if (target <= bucket) return bucket;
    }
    return kShortcutIconBuckets[6];
}

struct Settings {
    std::wstring hotkey = L"Alt+Q";  // display text, kept for older configs
    int hotkeyMods = 0;              // MOD_* flags actually registered
    int hotkeyVk = 0;                // virtual key actually registered
    bool hotkeyEnabled = true;
    bool hideAfterLaunch = true;
    bool autoInstallUpdate = true;  // install the download and restart when done
    int themeMode = 0;  // 0 = follow system, 1 = light, 2 = dark
    int winX = 0;  // 0,0 means "not stored yet" -> centre on the primary monitor
    int winY = 0;
    int winW = 0;  // 0 means "use the default size"
    int winH = 0;
    int layoutVersion = 0;  // bumped when the default window geometry changes
    int sidebarWidth = 0;   // 0 = default width
    int style = 0;          // 0 = 经典, 1 = 弥散玻璃
    int opacity = 100;      // window opacity in percent (20 - 100)
    ShortcutIconSize shortcutIconSize = ShortcutIconSize::Standard;
    std::wstring lastCategoryId;
    int nextCategoryId = 1;
    int nextItemId = 1;
};

// Limits from section 3.
inline constexpr size_t kMaxItemNameLen = 64;
inline constexpr size_t kMaxCategoryNameLen = 32;

} // namespace tb
