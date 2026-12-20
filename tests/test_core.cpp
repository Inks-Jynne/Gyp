// Unit tests for the core layer (Model + Store). Console app, no framework.
#include "core/AppPaths.h"
#include "core/Model.h"
#include "core/Store.h"
#include "core/Utf.h"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

namespace {

int g_failures = 0;
int g_checks = 0;

void Check(bool condition, const char* what, int line) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("  FAIL(line %d): %s\n", line, what);
    }
}

#define CHECK(cond) Check((cond), #cond, __LINE__)

std::wstring TempRoot() {
    wchar_t buf[MAX_PATH] = {};
    ::GetTempPathW(MAX_PATH, buf);
    std::wstring dir = std::wstring(buf) + L"GypTests";
    ::CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

void ClearDir(const std::wstring& dir) {
    WIN32_FIND_DATAW fd{};
    HANDLE h = ::FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == L'.') continue;
        const std::wstring path = dir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            ClearDir(path);
        ::DeleteFileW(path.c_str());
        ::RemoveDirectoryW(path.c_str());
    } while (::FindNextFileW(h, &fd));
    ::FindClose(h);
}

void TestModelBasics() {
    std::printf("Model: defaults and categories\n");
    tb::Model model;
    model.EnsureDefaultCategory();
    CHECK(model.Categories().size() == 1);
    CHECK(model.Categories()[0].name == L"\u5e38\u7528");

    const std::wstring dev = model.CreateCategory(L"\u5f00\u53d1");
    CHECK(model.Categories().size() == 2);
    CHECK(model.Categories()[1].id == dev);

    CHECK(model.RenameCategory(dev, L"Dev"));
    CHECK(model.Categories()[1].name == L"Dev");
    CHECK(!model.RenameCategory(dev, L""));

    const std::wstring first = model.Categories()[0].id;
    CHECK(model.DeleteCategory(first));
    CHECK(model.Categories().size() == 1);
    CHECK(!model.DeleteCategory(dev));
}

void TestItems() {
    std::printf("Model: item insert / move / duplicate\n");
    tb::Model model;
    model.EnsureDefaultCategory();
    const std::wstring cat = model.Categories()[0].id;
    const std::wstring other = model.CreateCategory(L"Other");

    tb::Item a; a.name = L"A"; a.kind = tb::kKindPath; a.target = L"C:\\A.exe";
    tb::Item b; b.name = L"B"; b.kind = tb::kKindPath; b.target = L"C:\\B.exe";
    tb::Item c; c.name = L"C"; c.kind = tb::kKindPath; c.target = L"C:\\C.exe";
    CHECK(model.InsertItem(cat, a) == 0);
    CHECK(model.InsertItem(cat, b) == 1);
    CHECK(model.InsertItem(cat, c) == 2);

    CHECK(model.IndexOfTarget(cat, L"c:\\a.exe") == 0);
    CHECK(model.IndexOfTarget(cat, L"C:\\Z.exe") == -1);
    CHECK(model.IndexOfTarget(other, L"C:\\A.exe") == -1);

    CHECK(model.MoveItemWithin(cat, 2, 0));
    const auto& items = model.Categories()[0].items;
    CHECK(items[0].name == L"C" && items[1].name == L"A" && items[2].name == L"B");

    CHECK(model.MoveItemToCategory(cat, items[2].id, other));
    CHECK(model.Categories()[0].items.size() == 2);
    CHECK(model.Categories()[1].items.size() == 1);
    CHECK(model.Categories()[1].items[0].name == L"B");

    CHECK(model.RenameItem(cat, model.Categories()[0].items[0].id, L"C renamed"));
    CHECK(model.Categories()[0].items[0].name == L"C renamed");
    CHECK(model.RemoveItem(cat, model.Categories()[0].items[0].id));
    CHECK(model.Categories()[0].items.size() == 1);
}

void TestSerializeRoundTrip() {
    std::printf("Store: serialize / load round trip\n");
    const std::wstring dir = TempRoot();
    ClearDir(dir);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", dir.c_str());

    tb::Model model;
    model.EnsureDefaultCategory();
    const std::wstring cat = model.Categories()[0].id;
    model.Categories()[0].name = L"\u5e38\u7528";
    tb::Item it;
    it.name = L"Chrome \u6d4f\u89c8\u5668";
    it.kind = tb::kKindLink;
    it.target = L"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe";
    it.addedAt = 1795996800;
    model.InsertItem(cat, it);
    model.GetSettings().hideAfterLaunch = false;
    model.GetSettings().hotkey = L"Ctrl+Shift+T";
    model.GetSettings().winW = 900;
    model.GetSettings().lastCategoryId = cat;

    const std::string json = tb::Store::Serialize(model);
    CHECK(json.find("\"version\"") != std::string::npos);

    {
        tb::Store store;
        store.SaveNow(json);
    }

    CHECK(tb::paths::FileExists(tb::paths::JsonPath()));

    tb::Model loaded;
    tb::LoadReport report;
    {
        tb::Store store;
        CHECK(store.Load(loaded, report));
    }
    CHECK(report.loaded);
    CHECK(!report.corrupt);
    CHECK(loaded.Categories().size() == 1);
    CHECK(loaded.Categories()[0].name == L"\u5e38\u7528");
    CHECK(loaded.Categories()[0].items.size() == 1);
    CHECK(loaded.Categories()[0].items[0].name == L"Chrome \u6d4f\u89c8\u5668");
    CHECK(loaded.Categories()[0].items[0].kind == tb::kKindLink);
    CHECK(loaded.GetSettings().hideAfterLaunch == false);
    CHECK(loaded.GetSettings().hotkey == L"Ctrl+Shift+T");
    CHECK(loaded.GetSettings().winW == 900);

    {
        tb::Store store;
        store.SaveNow(tb::Store::Serialize(loaded));
    }
    CHECK(tb::paths::FileExists(tb::paths::JsonPath() + L".bak"));

    {
        HANDLE h = ::CreateFileW(tb::paths::JsonPath().c_str(), GENERIC_WRITE, 0, nullptr,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        const char junk[] = "{ this is not json";
        DWORD written = 0;
        ::WriteFile(h, junk, sizeof(junk) - 1, &written, nullptr);
        ::CloseHandle(h);
    }
    tb::Model recovered;
    tb::LoadReport report2;
    {
        tb::Store store;
        CHECK(store.Load(recovered, report2));
    }
    CHECK(report2.usedBackup);
    CHECK(recovered.Categories().size() == 1);

    ::DeleteFileW((tb::paths::JsonPath() + L".bak").c_str());
    {
        // No backup left: corrupt the (freshly rewritten) main file again.
        HANDLE h = ::CreateFileW(tb::paths::JsonPath().c_str(), GENERIC_WRITE, 0, nullptr,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        const char junk2[] = "{ broken again";
        DWORD written = 0;
        ::WriteFile(h, junk2, sizeof(junk2) - 1, &written, nullptr);
        ::CloseHandle(h);
    }
    tb::Model empty;
    tb::LoadReport report3;
    {
        tb::Store store;
        CHECK(!store.Load(empty, report3));
    }
    CHECK(report3.corrupt);
    CHECK(!report3.corruptCopy.empty());
    CHECK(empty.Categories().size() == 1);

    ClearDir(dir);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", nullptr);
}

void TestDebouncedSave() {
    std::printf("Store: debounced save and flush\n");
    const std::wstring dir = TempRoot() + L"\\debounce";
    ClearDir(dir);
    ::CreateDirectoryW(dir.c_str(), nullptr);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", dir.c_str());

    tb::Model model;
    model.EnsureDefaultCategory();
    const std::string json = tb::Store::Serialize(model);
    {
        tb::Store store;
        for (int i = 0; i < 20; ++i) store.RequestSave(json);
        store.Flush();
        CHECK(tb::paths::FileExists(tb::paths::JsonPath()));
    }

    tb::Model loaded;
    tb::LoadReport report;
    {
        tb::Store store;
        CHECK(store.Load(loaded, report));
    }
    CHECK(loaded.Categories().size() == 1);

    ClearDir(dir);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", nullptr);
}

void TestIdCounters() {
    std::printf("Model: ids are unique and not reused\n");
    tb::Model model;
    model.EnsureDefaultCategory();
    const std::wstring cat = model.Categories()[0].id;
    tb::Item a; a.name = L"A"; a.target = L"C:\\A";
    tb::Item b; b.name = L"B"; b.target = L"C:\\B";
    model.InsertItem(cat, a);
    model.InsertItem(cat, b);
    const std::wstring firstId = model.Categories()[0].items[0].id;
    model.RemoveItem(cat, firstId);
    tb::Item c; c.name = L"C"; c.target = L"C:\\C";
    model.InsertItem(cat, c);
    for (const auto& it : model.Categories()[0].items) CHECK(it.id != firstId);
}

void TestFolderTarget() {
    std::printf("Paths: folders are valid launch targets\n");
    const std::wstring dir = TempRoot() + L"\\foldertarget";
    ClearDir(dir);
    ::CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring file = dir + L"\\sample.txt";
    HANDLE h = ::CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) ::CloseHandle(h);

    CHECK(tb::paths::DirExists(dir));
    CHECK(!tb::paths::FileExists(dir));      // a folder is not a file ...
    CHECK(tb::paths::TargetExists(dir));     // ... but it is a valid target
    CHECK(tb::paths::TargetExists(file));
    CHECK(!tb::paths::TargetExists(dir + L"\\missing"));
    CHECK(!tb::paths::TargetExists(L""));

    ClearDir(dir);
}

void TestTolerantSettings() {
    std::printf("Store: a bad settings value falls back instead of failing\n");
    const std::wstring dir = TempRoot() + L"\\tolerant";
    ClearDir(dir);
    ::CreateDirectoryW(dir.c_str(), nullptr);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", dir.c_str());

    const std::string json =
        "{\"version\":1,\"settings\":{\"opacity\":\"80\",\"themeMode\":\"dark\","
        "\"hotkey\":42},\"categories\":[{\"id\":\"c1\",\"name\":\"KEEP\",\"items\":[]}]}";
    {
        HANDLE h = ::CreateFileW(tb::paths::JsonPath().c_str(), GENERIC_WRITE, 0, nullptr,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD written = 0;
        ::WriteFile(h, json.data(), static_cast<DWORD>(json.size()), &written, nullptr);
        ::CloseHandle(h);
    }

    tb::Model loaded;
    tb::LoadReport report;
    {
        tb::Store store;
        CHECK(store.Load(loaded, report));
    }
    CHECK(report.loaded);
    CHECK(!report.usedBackup);
    CHECK(loaded.Categories().size() == 1);
    CHECK(loaded.Categories()[0].name == L"KEEP");
    CHECK(loaded.GetSettings().opacity == 100);   // default, not the string

    ClearDir(dir);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", nullptr);
}

void TestBackupSurvivesRecovery() {
    std::printf("Store: recovery keeps a usable backup\n");
    const std::wstring dir = TempRoot() + L"\\recovery";
    ClearDir(dir);
    ::CreateDirectoryW(dir.c_str(), nullptr);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", dir.c_str());

    tb::Model good;
    good.EnsureDefaultCategory();
    good.RenameCategory(good.Categories()[0].id, L"KEEP");
    const std::string goodJson = tb::Store::Serialize(good);
    {
        tb::Store store;
        store.SaveNow(goodJson);
        store.SaveNow(goodJson);   // second write creates the .bak
    }
    CHECK(tb::paths::FileExists(tb::paths::JsonPath() + L".bak"));

    // Structural damage: categories must be an array.
    const std::string broken = "{\"version\":1,\"settings\":{},\"categories\":{}}";
    {
        HANDLE h = ::CreateFileW(tb::paths::JsonPath().c_str(), GENERIC_WRITE, 0, nullptr,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD written = 0;
        ::WriteFile(h, broken.data(), static_cast<DWORD>(broken.size()), &written, nullptr);
        ::CloseHandle(h);
    }

    tb::Model recovered;
    tb::LoadReport report;
    {
        tb::Store store;
        CHECK(store.Load(recovered, report));
        CHECK(report.usedBackup);
        CHECK(!report.corruptCopy.empty());   // the broken file was rotated away
        // First save after recovery must not push the broken file into .bak.
        store.SaveNow(tb::Store::Serialize(recovered));
    }

    std::string backupText;
    {
        HANDLE h = ::CreateFileW((tb::paths::JsonPath() + L".bak").c_str(), GENERIC_READ,
                                 FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                                 nullptr);
        CHECK(h != INVALID_HANDLE_VALUE);
        if (h != INVALID_HANDLE_VALUE) {
            char buffer[8192] = {};
            DWORD read = 0;
            ::ReadFile(h, buffer, sizeof(buffer) - 1, &read, nullptr);
            ::CloseHandle(h);
            backupText.assign(buffer, read);
        }
    }
    CHECK(backupText.find("\"KEEP\"") != std::string::npos);

    ClearDir(dir);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", nullptr);
}

void TestContinuousEditsReachDisk() {
    std::printf("Store: continuous edits still hit the disk\n");
    const std::wstring dir = TempRoot() + L"\\continuous";
    ClearDir(dir);
    ::CreateDirectoryW(dir.c_str(), nullptr);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", dir.c_str());

    tb::Model model;
    model.EnsureDefaultCategory();
    bool wrote = false;
    {
        tb::Store store;
        for (int i = 0; i < 40 && !wrote; ++i) {
            model.CreateCategory(L"C" + std::to_wstring(i));
            store.RequestSave(tb::Store::Serialize(model));
            // The ceiling (kMaxDelayMs) must flush long before this loop ends.
            for (int tick = 0; tick < 6; ++tick) {
                ::Sleep(20);
                if (tb::paths::FileExists(tb::paths::JsonPath())) {
                    wrote = true;
                    break;
                }
            }
        }
        store.Flush();
    }
    CHECK(wrote);
    CHECK(tb::paths::FileExists(tb::paths::JsonPath()));

    ClearDir(dir);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", nullptr);
}

void TestBatchInsert() {
    std::printf("Model: bulk insert notifies once\n");
    tb::Model model;
    model.EnsureDefaultCategory();
    const std::wstring cat = model.Categories()[0].id;

    int changes = 0;
    model.SetChangeHandler([&changes] { ++changes; });

    std::vector<tb::Item> batch;
    for (int i = 0; i < 1000; ++i) {
        tb::Item item;
        item.name = L"Item" + std::to_wstring(i);
        item.target = L"C:\\no\\such\\file" + std::to_wstring(i) + L".exe";
        batch.push_back(item);
    }
    batch.push_back(batch[0]);  // duplicate target must be skipped
    const int added = model.InsertItems(cat, batch);
    CHECK(added == 1000);
    CHECK(changes == 1);
    CHECK(model.Categories()[0].items.size() == 1000);
}

void WriteText(const std::wstring& path, const std::string& text) {
    HANDLE h = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    ::WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    ::CloseHandle(h);
}

std::string ReadText(const std::wstring& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void TestVersionValidationAndBackup() {
    std::printf("Store: invalid or newer version, backup recovery\n");
    const std::wstring dir = TempRoot() + L"\\versions";
    ClearDir(dir);
    ::CreateDirectoryW(dir.c_str(), nullptr);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", dir.c_str());
    const std::wstring main = tb::paths::JsonPath();
    const std::wstring bak = main + L".bak";

    tb::Model good;
    good.EnsureDefaultCategory();
    good.RenameCategory(good.Categories()[0].id, L"GOOD");
    const std::string goodJson = tb::Store::Serialize(good);
    {
        tb::Store store;
        CHECK(store.SaveNow(goodJson));
        CHECK(store.SaveNow(goodJson));
    }
    CHECK(tb::paths::FileExists(bak));

    // A string version is a corrupt main file: the valid backup must win.
    WriteText(main, "{\"version\":\"1\",\"settings\":{},\"categories\":[{\"id\":\"c1\",\"name\":\"BAD\",\"items\":[]}]}");
    {
        tb::Model loaded;
        tb::LoadReport report;
        tb::Store store;
        CHECK(store.Load(loaded, report));
        CHECK(report.usedBackup);
        CHECK(!report.tooNew);
        CHECK(loaded.Categories().size() == 1);
        CHECK(loaded.Categories()[0].name == L"GOOD");
    }

    // Main and backup both invalid: start empty, never throw.
    WriteText(main, "{\"version\":null,\"categories\":{}}");
    WriteText(bak, "{\"version\":[],\"categories\":[]}");
    {
        tb::Model loaded;
        tb::LoadReport report;
        tb::Store store;
        CHECK(!store.Load(loaded, report));
        CHECK(report.corrupt);
        CHECK(loaded.Categories().size() == 1);
    }
    ClearDir(dir);
    WriteText(main, goodJson);

    // A future integer version stays read-only and keeps its content visible.
    const std::string future = "{\"version\":99,\"settings\":{},\"categories\":[{\"id\":\"c1\",\"name\":\"FUTURE\",\"items\":[{\"id\":\"i1\",\"name\":\"One\",\"kind\":\"link\",\"target\":\"C:\\\\x.exe\"}]}]}";
    WriteText(main, future);
    {
        tb::Model loaded;
        tb::LoadReport report;
        tb::Store store;
        CHECK(store.Load(loaded, report));
        CHECK(report.tooNew);
        CHECK(!report.usedBackup);
        CHECK(store.ReadOnly());
        CHECK(loaded.Categories().size() == 1);
        CHECK(loaded.Categories()[0].name == L"FUTURE");
        CHECK(loaded.Categories()[0].items.size() == 1);
        // Even a direct save request must not touch the future file.
        (void)store.SaveNow("{\"version\":1}");
        CHECK(ReadText(main) == future);
    }

    // A correct ordinary main file is fine even when a stale backup exists.
    WriteText(bak, "not json");
    WriteText(main, "{\"version\":1,\"settings\":{},\"categories\":[{\"id\":\"c1\",\"name\":\"OK\",\"items\":[]}]}");
    {
        tb::Model loaded;
        tb::LoadReport report;
        tb::Store store;
        CHECK(store.Load(loaded, report));
        CHECK(report.loaded);
        CHECK(!report.usedBackup);
        CHECK(!report.tooNew);
        CHECK(!store.ReadOnly());
        CHECK(loaded.Categories()[0].name == L"OK");
    }
    ClearDir(dir);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", nullptr);
}

void TestSaveFailureIsBoundedAndRecovers() {
    std::printf("Store: failed writes do not block and keep the newest snapshot\n");
    const std::wstring dir = TempRoot() + L"\\savefail";
    ClearDir(dir);
    ::CreateDirectoryW(dir.c_str(), nullptr);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", dir.c_str());
    const std::wstring blocker = tb::paths::JsonPath() + L".tmp";
    CHECK(::CreateDirectoryW(blocker.c_str(), nullptr) != FALSE);
    // Earlier tests share this process-wide data directory.
    ::DeleteFileW(tb::paths::JsonPath().c_str());
    ::DeleteFileW((tb::paths::JsonPath() + L".bak").c_str());

    auto jsonWith = [](const char* name) {
        return std::string("{\"version\":1,\"settings\":{},\"categories\":[{\"id\":\"c1\",\"name\":\"") +
               name + "\",\"items\":[]}]}";
    };
    {
        tb::Store store;
        const std::uint64_t first = store.RequestSave(jsonWith("FIRST"));
        CHECK(store.WaitForAttempt(first, std::chrono::milliseconds(1500)));
        CHECK(store.LastWriteFailed());
        CHECK(store.Pending());

        // SaveNow must finish after the attempt, not wait for a successful write.
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = store.SaveNow(jsonWith("SECOND"), std::chrono::milliseconds(400));
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count();
        CHECK(!ok);
        CHECK(ms < 900);
        CHECK(store.LastWriteFailed());

        // A newer snapshot replaces the failed one; nothing is written yet.
        const std::uint64_t latest = store.RequestSave(jsonWith("LATEST"));
        CHECK(store.WaitForAttempt(latest, std::chrono::milliseconds(800)));
        CHECK(store.LastWriteFailed());
        CHECK(!tb::paths::FileExists(tb::paths::JsonPath()));

        // Heal the disk, retry: the newest snapshot must land.
        CHECK(::RemoveDirectoryW(blocker.c_str()) != FALSE);
        store.RetryFailed();
        bool saved = false;
        for (int i = 0; i < 60 && !saved; ++i) {
            ::Sleep(25);
            saved = !store.LastWriteFailed() && !store.Pending();
        }
        CHECK(saved);
        const std::string written = ReadText(tb::paths::JsonPath());
        CHECK(written.find("LATEST") != std::string::npos);
        CHECK(written.find("FIRST") == std::string::npos);
        CHECK(written.find("SECOND") == std::string::npos);

        // Failing again, then closing, must still be bounded.
        CHECK(::CreateDirectoryW(blocker.c_str(), nullptr) != FALSE);
        const std::uint64_t again = store.RequestSave(jsonWith("AGAIN"));
        CHECK(store.WaitForAttempt(again, std::chrono::milliseconds(1000)));
        const auto t1 = std::chrono::steady_clock::now();
        store.Shutdown();
        const auto closeMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t1).count();
        CHECK(closeMs < 1200);
    }
    // Remove the blocker directory so later tests share a writable data dir.
    ::RemoveDirectoryW(blocker.c_str());
    ClearDir(dir);
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", nullptr);
}

void TestShortcutIconSizeSetting() {
    std::printf("Store: shortcut icon size tier (small / standard / large)\n");
    using tb::ShortcutIconSize;
    // One shared table drives the grid, DisplayIconSize and the icon bucket.
    const tb::ShortcutIconMetrics small = tb::ShortcutIconMetricsFor(ShortcutIconSize::Small);
    const tb::ShortcutIconMetrics standard = tb::ShortcutIconMetricsFor(ShortcutIconSize::Standard);
    const tb::ShortcutIconMetrics large = tb::ShortcutIconMetricsFor(ShortcutIconSize::Large);
    CHECK(small.iconDip == 32.0f && small.cellDip == 80.0f);
    CHECK(standard.iconDip == 48.0f && standard.cellDip == 96.0f);
    CHECK(large.iconDip == 64.0f && large.cellDip == 112.0f);
    CHECK(tb::Settings{}.shortcutIconSize == ShortcutIconSize::Standard);
    // The icon cache bucket is derived from the same tier table: DIP * DPI scale,
    // rounded up to the next supported pixel size.
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Small, 1.0f) == 32);
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Small, 1.25f) == 40);
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Small, 1.5f) == 48);
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Small, 2.0f) == 64);
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Standard, 1.0f) == 48);
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Standard, 1.25f) == 64);
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Standard, 1.5f) == 96);
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Standard, 2.0f) == 96);
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Large, 1.0f) == 64);
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Large, 1.25f) == 96);
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Large, 1.5f) == 96);
    CHECK(tb::ShortcutIconBucketFor(ShortcutIconSize::Large, 2.0f) == 128);

    // paths::DataDir() is process-wide; earlier tests already pinned it to
    // TempRoot(), so reset that shared directory for a clean fixture.
    auto resetDir = [] {
        const std::wstring root = TempRoot();
        ClearDir(root);
        ::CreateDirectoryW(root.c_str(), nullptr);
    };
    resetDir();
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", TempRoot().c_str());
    const std::wstring main = tb::paths::JsonPath();

    auto makeModel = [](ShortcutIconSize tier) {
        tb::Model model;
        model.EnsureDefaultCategory();
        model.RenameCategory(model.Categories()[0].id, L"KEEP");
        model.GetSettings().shortcutIconSize = tier;
        return model;
    };

    // Each tier serializes to the agreed string and survives a real disk round trip.
    struct TierName { ShortcutIconSize tier; const char* name; };
    const TierName tiers[] = {{ShortcutIconSize::Small, "small"},
                              {ShortcutIconSize::Standard, "standard"},
                              {ShortcutIconSize::Large, "large"}};
    for (const TierName& entry : tiers) {
        resetDir();
        const std::string json = tb::Store::Serialize(makeModel(entry.tier));
        const std::string field = std::string("\"shortcutIconSize\": \"") + entry.name + "\"";
        CHECK(json.find(field) != std::string::npos);
        {
            tb::Store store;
            CHECK(store.SaveNow(json));
        }
        tb::Model loaded;
        tb::LoadReport report;
        {
            tb::Store store;
            CHECK(store.Load(loaded, report));
        }
        CHECK(report.loaded && !report.usedBackup && !report.corrupt && !report.tooNew);
        CHECK(loaded.GetSettings().shortcutIconSize == entry.tier);
        CHECK(loaded.Categories().size() == 1 && loaded.Categories()[0].name == L"KEEP");
    }

    // Old config: the field is absent, every existing setting still loads and
    // the new option takes its default (standard).
    resetDir();
    WriteText(main, "{\"version\":1,\"settings\":{\"opacity\":80},\"categories\":[{\"id\":\"c1\",\"name\":\"OLD\",\"items\":[]}]}");
    {
        tb::Model loaded;
        tb::LoadReport report;
        tb::Store store;
        CHECK(store.Load(loaded, report));
        CHECK(report.loaded && !report.usedBackup);
        CHECK(loaded.GetSettings().shortcutIconSize == ShortcutIconSize::Standard);
        CHECK(loaded.GetSettings().opacity == 80);
        CHECK(loaded.Categories().size() == 1 && loaded.Categories()[0].name == L"OLD");
    }

    // Wrong type or an unknown string is ignored for this option only: standard
    // is used, the rest of the library stays intact, and no backup is touched.
    const char* badValues[] = {"\"2\"", "\"huge\"", "\"Standard\"", "\" small\"", "true",
                               "null", "{}", "[]", "1.5"};
    for (const char* value : badValues) {
        resetDir();
        const std::string doc =
            std::string("{\"version\":1,\"settings\":{\"opacity\":75,\"shortcutIconSize\":") + value +
            "},\"categories\":[{\"id\":\"c1\",\"name\":\"KEEP\",\"items\":[]}]}";
        WriteText(main, doc);
        tb::Model loaded;
        tb::LoadReport report;
        {
            tb::Store store;
            CHECK(store.Load(loaded, report));
        }
        CHECK(report.loaded && !report.usedBackup && !report.corrupt);
        CHECK(loaded.GetSettings().shortcutIconSize == ShortcutIconSize::Standard);
        CHECK(loaded.GetSettings().opacity == 75);
        CHECK(loaded.Categories().size() == 1 && loaded.Categories()[0].name == L"KEEP");
    }

    // Cache generation suffix: icon PNGs written by 1.0.10 and earlier were
    // decoded as premultiplied and carried white halos. The v2 filename keeps
    // upgraded installs from ever serving those stale images again.
    const std::wstring cachePath = tb::paths::IconCachePath(L"i7", 48);
    CHECK(cachePath.rfind(tb::paths::IconsDir(), 0) == 0);
    CHECK(cachePath.find(L"i7@48.v2.png") != std::wstring::npos);

    ClearDir(TempRoot());
    ::SetEnvironmentVariableW(L"GYP_DATA_DIR", nullptr);
}

} // namespace

int main() {
    std::printf("Gyp core tests\n");
    TestModelBasics();
    TestItems();
    TestSerializeRoundTrip();
    TestDebouncedSave();
    TestIdCounters();
    TestFolderTarget();
    TestTolerantSettings();
    TestBackupSurvivesRecovery();
    TestContinuousEditsReachDisk();
    TestBatchInsert();
    TestVersionValidationAndBackup();
    TestSaveFailureIsBoundedAndRecovers();
    TestShortcutIconSizeSetting();
    std::printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
