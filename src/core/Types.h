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
    std::wstring lastCategoryId;
    int nextCategoryId = 1;
    int nextItemId = 1;
};

// Limits from section 3.
inline constexpr size_t kMaxItemNameLen = 64;
inline constexpr size_t kMaxCategoryNameLen = 32;

} // namespace tb
