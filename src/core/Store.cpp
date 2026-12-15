#include "Store.h"
#include "AppPaths.h"
#include "Utf.h"

#include <nlohmann/json.hpp>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

namespace tb {
namespace {

using Json = nlohmann::ordered_json;

enum class ParseResult { Ok, TooNew, Error };

bool ReadAllBytes(const std::wstring& path, std::string& out) {
    HANDLE h = ::CreateFileW(path.c_str(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!::GetFileSizeEx(h, &size) || size.QuadPart <= 0 || size.QuadPart > (64LL << 20)) {
        ::CloseHandle(h);
        return false;
    }
    out.assign(static_cast<size_t>(size.QuadPart), '\0');
    DWORD total = 0;
    while (total < out.size()) {
        DWORD got = 0;
        if (!::ReadFile(h, out.data() + total, static_cast<DWORD>(out.size() - total), &got, nullptr) || got == 0) {
            ::CloseHandle(h);
            return false;
        }
        total += got;
    }
    ::CloseHandle(h);
    // Strip an UTF-8 BOM if some editor added one.
    if (out.size() >= 3 && static_cast<unsigned char>(out[0]) == 0xEF &&
        static_cast<unsigned char>(out[1]) == 0xBB && static_cast<unsigned char>(out[2]) == 0xBF) {
        out.erase(0, 3);
    }
    return true;
}

// Reading a single field must never throw: a wrong type falls back to the
// default instead of losing the whole library.
bool HasKey(const Json& object, const char* key) {
    return object.is_object() && object.contains(key);
}

std::wstring ReadWString(const Json& object, const char* key, const std::wstring& fallback) {
    if (!HasKey(object, key)) return fallback;
    const Json& value = object[key];
    if (value.is_string()) return FromUtf8(value.get<std::string>());
    return fallback;
}

std::string ReadString(const Json& object, const char* key, const std::string& fallback) {
    if (!HasKey(object, key)) return fallback;
    const Json& value = object[key];
    if (value.is_string()) return value.get<std::string>();
    return fallback;
}

int ReadInt(const Json& object, const char* key, int fallback) {
    if (!HasKey(object, key)) return fallback;
    const Json& value = object[key];
    if (value.is_number_integer()) return value.get<int>();
    if (value.is_number_unsigned()) return static_cast<int>(value.get<unsigned>());
    if (value.is_number_float()) return static_cast<int>(value.get<double>());
    return fallback;
}

std::int64_t ReadInt64(const Json& object, const char* key, std::int64_t fallback) {
    if (!HasKey(object, key)) return fallback;
    const Json& value = object[key];
    if (value.is_number_integer()) return value.get<std::int64_t>();
    if (value.is_number_unsigned()) return static_cast<std::int64_t>(value.get<unsigned long long>());
    if (value.is_number_float()) return static_cast<std::int64_t>(value.get<double>());
    return fallback;
}

bool ReadBool(const Json& object, const char* key, bool fallback) {
    if (!HasKey(object, key)) return fallback;
    const Json& value = object[key];
    if (value.is_boolean()) return value.get<bool>();
    return fallback;
}

// The shortcut icon tier is an optional setting: absent, wrong-typed or
// unknown values fall back to standard without failing the whole config and
// without rotating a backup. Names are part of the on-disk format.
ShortcutIconSize ReadShortcutIconSize(const Json& object, const char* key,
                                      ShortcutIconSize fallback) {
    if (!HasKey(object, key)) return fallback;
    const Json& value = object[key];
    if (!value.is_string()) return fallback;
    const std::string& name = value.get_ref<const std::string&>();
    if (name == "small") return ShortcutIconSize::Small;
    if (name == "standard") return ShortcutIconSize::Standard;
    if (name == "large") return ShortcutIconSize::Large;
    return fallback;
}

const char* ShortcutIconSizeKey(ShortcutIconSize size) {
    switch (size) {
    case ShortcutIconSize::Small: return "small";
    case ShortcutIconSize::Large: return "large";
    case ShortcutIconSize::Standard:
    default: return "standard";
    }
}

ParseResult ParseInto(const std::string& text, Model& model, std::wstring& error) {
    Json doc;
    try {
        doc = Json::parse(text);
    } catch (const std::exception& e) {
        error = FromUtf8(e.what());
        return ParseResult::Error;
    }
    if (!doc.is_object()) {
        error = L"root is not an object";
        return ParseResult::Error;
    }

    // The version field must be an integer. A wrong type is just another kind of
    // corruption: report it so Load() can fall back to the backup copy.
    bool tooNew = false;
    if (doc.contains("version")) {
        const Json& v = doc["version"];
        if (v.is_number_unsigned()) {
            const std::uint64_t raw = v.get<std::uint64_t>();
            if (raw > static_cast<std::uint64_t>(Store::kFormatVersion)) tooNew = true;
        } else if (v.is_number_integer()) {
            if (v.get<std::int64_t>() > Store::kFormatVersion) tooNew = true;
        } else if (v.is_number_float()) {
            const double raw = v.get<double>();
            if (!std::isfinite(raw) || std::floor(raw) != raw || raw < -2147483648.0 ||
                raw > 2147483647.0) {
                error = L"version \u5b57\u6bb5\u7c7b\u578b\u65e0\u6548";
                return ParseResult::Error;
            }
            if (raw > Store::kFormatVersion) tooNew = true;
        } else {
            error = L"version \u5b57\u6bb5\u7c7b\u578b\u65e0\u6548";
            return ParseResult::Error;
        }
    }

    model.Reset();
    Settings& settings = model.GetSettings();

    if (doc.contains("settings") && doc["settings"].is_object()) {
        const Json& s = doc["settings"];
        settings.hotkey = ReadWString(s, "hotkey", settings.hotkey);
        settings.hideAfterLaunch = ReadBool(s, "hideAfterLaunch", settings.hideAfterLaunch);
    settings.autoInstallUpdate = ReadBool(s, "autoInstallUpdate", settings.autoInstallUpdate);
        settings.themeMode = ReadInt(s, "themeMode", settings.themeMode);
        settings.hotkeyEnabled = ReadBool(s, "hotkeyEnabled", settings.hotkeyEnabled);
        settings.layoutVersion = ReadInt(s, "layoutVersion", settings.layoutVersion);
        settings.sidebarWidth = ReadInt(s, "sidebarWidth", settings.sidebarWidth);
        settings.style = ReadInt(s, "style", settings.style);
        settings.opacity = ReadInt(s, "opacity", settings.opacity);
        settings.shortcutIconSize = ReadShortcutIconSize(s, "shortcutIconSize",
                                                         kDefaultShortcutIconSize);
        settings.hotkeyMods = ReadInt(s, "hotkeyMods", settings.hotkeyMods);
        settings.hotkeyVk = ReadInt(s, "hotkeyVk", settings.hotkeyVk);
        settings.lastCategoryId = ReadWString(s, "lastCategoryId", settings.lastCategoryId);
        settings.nextCategoryId = ReadInt(s, "nextCategoryId", 1);
        settings.nextItemId = ReadInt(s, "nextItemId", 1);
        if (s.contains("window") && s["window"].is_object()) {
            const Json& win = s["window"];
            settings.winX = ReadInt(win, "x", settings.winX);
            settings.winY = ReadInt(win, "y", settings.winY);
            settings.winW = ReadInt(win, "w", settings.winW);
            settings.winH = ReadInt(win, "h", settings.winH);
        }
    }

    // A structurally broken library (categories not an array, items not an array)
    // is not recoverable in place: report it so the backup gets a chance.
    if (doc.contains("categories") && !doc["categories"].is_array()) {
        error = L"categories 不是数组";
        return ParseResult::Error;
    }

    if (doc.contains("categories") && doc["categories"].is_array()) {
        for (const Json& cj : doc["categories"]) {
            if (!cj.is_object()) continue;
            Category c;
            c.id = ReadWString(cj, "id", std::wstring());
            c.name = ReadWString(cj, "name", std::wstring());
            if (c.id.empty()) continue;
            if (cj.contains("items") && !cj["items"].is_array()) {
                error = L"items 不是数组";
                return ParseResult::Error;
            }
            if (cj.contains("items")) {
                for (const Json& ij : cj["items"]) {
                    if (!ij.is_object()) continue;
                    Item it;
                    it.id = ReadWString(ij, "id", std::wstring());
                    it.name = ReadWString(ij, "name", std::wstring());
                    it.kind = ReadWString(ij, "kind", L"path");
                    it.target = ReadWString(ij, "target", std::wstring());
                    it.addedAt = ReadInt64(ij, "addedAt", 0);
                    it.workDir = ReadWString(ij, "workDir", std::wstring());
                    it.args = ReadWString(ij, "args", std::wstring());
                    it.iconPath = ReadWString(ij, "iconPath", std::wstring());
                    it.runAsAdmin = ReadBool(ij, "runAsAdmin", false);
                    if (it.id.empty()) continue;
                    c.items.push_back(std::move(it));
                }
            }
            model.Categories().push_back(std::move(c));
        }
    }
    return tooNew ? ParseResult::TooNew : ParseResult::Ok;
}

std::wstring TimestampForFileName() {
    SYSTEMTIME st{};
    ::GetLocalTime(&st);
    wchar_t buf[64] = {};
    ::swprintf(buf, 64, L"%04d%02d%02d-%02d%02d%02d", st.wYear, st.wMonth, st.wDay,
               st.wHour, st.wMinute, st.wSecond);
    return buf;
}

} // namespace

struct Store::Impl {
    std::mutex mutex;
    std::condition_variable cv;
    std::string pending;
    std::uint64_t pendingGen = 0;
    bool hasPending = false;
    bool immediate = false;
    bool writing = false;
    bool quit = false;
    bool readOnly = false;
    bool writeFailed = false;
    bool workerExited = false;
    bool recoveredFromBackup = false;
    std::uint64_t requestedGen = 0;
    std::uint64_t attemptedGen = 0;
    std::uint64_t succeededGen = 0;
    std::chrono::steady_clock::time_point requestedAt{};
    std::chrono::steady_clock::time_point firstPendingAt{};
    std::chrono::steady_clock::time_point retryAfter{};
    std::thread worker;

    void WorkerLoop();
    bool WriteAtomic(const std::string& json);
};

bool Store::Impl::WriteAtomic(const std::string& json) {
    if (!paths::EnsureDataDirs()) return false;
    const std::wstring path = paths::JsonPath();
    const std::wstring tmp = path + L".tmp";
    const std::wstring bak = path + L".bak";

    HANDLE h = ::CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    DWORD written = 0;
    ok = ::WriteFile(h, json.data(), static_cast<DWORD>(json.size()), &written, nullptr) != FALSE &&
         written == json.size();
    if (ok) ok = ::FlushFileBuffers(h) != FALSE;
    ::CloseHandle(h);
    if (!ok) {
        ::DeleteFileW(tmp.c_str());
        return false;
    }

    bool installed = false;
    if (recoveredFromBackup) {
        // Keep the verified backup: replace the main file without touching .bak.
        installed = ::MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
        if (installed) recoveredFromBackup = false;
    } else {
        installed = ::ReplaceFileW(path.c_str(), tmp.c_str(), bak.c_str(),
                                   REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr) != FALSE;
        if (!installed) {
            installed = ::MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
        }
    }
    if (!installed) {
        ::DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

void Store::Impl::WorkerLoop() {
    std::unique_lock<std::mutex> lock(mutex);
    for (;;) {
        if (quit) break;
        if (!hasPending) {
            cv.wait(lock, [this] { return quit || hasPending; });
            continue;
        }
        const auto now = std::chrono::steady_clock::now();
        std::chrono::steady_clock::time_point due;
        if (retryAfter.time_since_epoch().count() != 0) {
            due = retryAfter;
        } else if (immediate) {
            due = now;
        } else {
            due = requestedAt + std::chrono::milliseconds(Store::kDebounceMs);
            if (firstPendingAt.time_since_epoch().count() != 0) {
                const auto ceiling = firstPendingAt + std::chrono::milliseconds(Store::kMaxDelayMs);
                if (ceiling < due) due = ceiling;
            }
        }
        if (due > now) {
            // Woken early by a newer request; recompute the deadline.
            cv.wait_until(lock, due);
            continue;
        }

        std::string job = std::move(pending);
        const std::uint64_t gen = pendingGen;
        hasPending = false;
        immediate = false;
        writing = true;
        retryAfter = {};
        lock.unlock();
        const bool ok = WriteAtomic(job);
        lock.lock();
        writing = false;
        if (quit) {
            // Shutting down: one attempt is all the exit path waits for. The exit
            // flush observed attemptedGen; nothing else may block the destructor.
            attemptedGen = std::max(attemptedGen, gen);
            cv.notify_all();
            break;
        }
        attemptedGen = std::max(attemptedGen, gen);
        if (ok) {
            succeededGen = std::max(succeededGen, gen);
            writeFailed = false;
            retryAfter = {};
            if (hasPending) {
                // A newer snapshot arrived while we were writing. Give it its own
                // debounce window so the newest state is what lands next.
                requestedAt = std::chrono::steady_clock::now();
                if (firstPendingAt.time_since_epoch().count() == 0) firstPendingAt = requestedAt;
            } else {
                firstPendingAt = {};
            }
        } else {
            writeFailed = true;
            if (!hasPending) {
                // Keep this snapshot for the automatic retry; if a newer snapshot
                // arrived during the failed write it already replaced this one.
                pending = std::move(job);
                pendingGen = gen;
                hasPending = true;
            }
            firstPendingAt = {};
            retryAfter = std::chrono::steady_clock::now() + std::chrono::milliseconds(Store::kRetryMs);
        }
        cv.notify_all();
    }
    workerExited = true;
    cv.notify_all();
}

Store::Store() : impl_(std::make_shared<Impl>()) {
    auto state = impl_;
    impl_->worker = std::thread([state] { state->WorkerLoop(); });
}

Store::~Store() { Shutdown(); }

void Store::SetReadOnly(bool value) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->readOnly = value;
}

bool Store::ReadOnly() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->readOnly;
}

bool Store::Load(Model& model, LoadReport& report) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->readOnly = false;
    impl_->recoveredFromBackup = false;
    report = LoadReport{};
    const std::wstring path = paths::JsonPath();
    std::wstring error;

    // Parse into a scratch model first: a half-parsed file must never leave the
    // live library in a mixed state.
    auto adopt = [&model](Model& source) {
        model = std::move(source);
        model.NormalizeAfterLoad();
    };

    std::string text;
    const bool haveMain = ReadAllBytes(path, text);
    if (haveMain) {
        Model candidate;
        const ParseResult result = ParseInto(text, candidate, error);
        if (result == ParseResult::Ok) {
            adopt(candidate);
            report.loaded = true;
            return true;
        }
        if (result == ParseResult::TooNew) {
            adopt(candidate);
            report.loaded = true;
            report.tooNew = true;
            report.detail = L"data.json 使用的数据格式版本比当前程序新，已进入只读模式。";
            impl_->readOnly = true;
            return true;
        }
        report.detail = error;
    }

    // data.json is missing or broken: try the last good copy.
    std::string backupText;
    if (ReadAllBytes(path + L".bak", backupText)) {
        Model candidate;
        const ParseResult result = ParseInto(backupText, candidate, error);
        if (result == ParseResult::Ok || result == ParseResult::TooNew) {
            adopt(candidate);
            report.loaded = true;
            report.usedBackup = true;
            report.tooNew = (result == ParseResult::TooNew);
            if (report.tooNew) impl_->readOnly = true;
            report.detail = L"data.json 无法读取，已从 data.json.bak 恢复。";
            // Move the broken file out of the way and protect the verified
            // backup: the next save must not rotate the corrupt file into .bak.
            impl_->recoveredFromBackup = true;
            if (haveMain) {
                const std::wstring corruptPath = path + L".corrupt-" + TimestampForFileName();
                if (::MoveFileExW(path.c_str(), corruptPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                    report.corruptCopy = corruptPath;
                }
            }
            return true;
        }
    }

    model.Reset();
    model.EnsureDefaultCategory();
    model.NormalizeAfterLoad();

    if (haveMain) {
        report.corrupt = true;
        report.loaded = false;
        const std::wstring corruptPath = path + L".corrupt-" + TimestampForFileName();
        if (::MoveFileExW(path.c_str(), corruptPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            report.corruptCopy = corruptPath;
        }
    }
    return false;
}

std::string Store::Serialize(const Model& model) {
    const Settings& s = model.GetSettings();
    Json doc;
    doc["version"] = kFormatVersion;

    Json settings;
    settings["hotkey"] = ToUtf8(s.hotkey);
    settings["hotkeyMods"] = s.hotkeyMods;
    settings["hotkeyVk"] = s.hotkeyVk;
    settings["hideAfterLaunch"] = s.hideAfterLaunch;
    settings["autoInstallUpdate"] = s.autoInstallUpdate;
    settings["themeMode"] = s.themeMode;
    settings["hotkeyEnabled"] = s.hotkeyEnabled;
    settings["layoutVersion"] = s.layoutVersion;
    settings["sidebarWidth"] = s.sidebarWidth;
    settings["style"] = s.style;
    settings["opacity"] = s.opacity;
    settings["shortcutIconSize"] = ShortcutIconSizeKey(s.shortcutIconSize);
    Json win;
    win["x"] = s.winX;
    win["y"] = s.winY;
    win["w"] = s.winW;
    win["h"] = s.winH;
    settings["window"] = std::move(win);
    settings["lastCategoryId"] = ToUtf8(s.lastCategoryId);
    settings["nextCategoryId"] = s.nextCategoryId;
    settings["nextItemId"] = s.nextItemId;
    doc["settings"] = std::move(settings);

    Json categories = Json::array();
    for (const auto& c : model.Categories()) {
        Json cj;
        cj["id"] = ToUtf8(c.id);
        cj["name"] = ToUtf8(c.name);
        Json items = Json::array();
        for (const auto& it : c.items) {
            Json ij;
            ij["id"] = ToUtf8(it.id);
            ij["name"] = ToUtf8(it.name);
            ij["kind"] = ToUtf8(it.kind);
            ij["target"] = ToUtf8(it.target);
            ij["addedAt"] = it.addedAt;
            if (!it.workDir.empty()) ij["workDir"] = ToUtf8(it.workDir);
            if (!it.args.empty()) ij["args"] = ToUtf8(it.args);
            if (!it.iconPath.empty()) ij["iconPath"] = ToUtf8(it.iconPath);
            if (it.runAsAdmin) ij["runAsAdmin"] = true;
            items.push_back(std::move(ij));
        }
        cj["items"] = std::move(items);
        categories.push_back(std::move(cj));
    }
    doc["categories"] = std::move(categories);

    return doc.dump(2, ' ', false, Json::error_handler_t::replace);
}


std::uint64_t Store::RequestSave(std::string json, bool urgent) {
    auto state = impl_;
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->readOnly || state->quit) return state->requestedGen;
    const auto now = std::chrono::steady_clock::now();
    const bool wasPending = state->hasPending;
    const bool keepImmediate = wasPending && state->immediate;
    ++state->requestedGen;
    state->pending = std::move(json);
    state->pendingGen = state->requestedGen;
    state->hasPending = true;
    state->immediate = urgent || keepImmediate;
    state->requestedAt = now;
    state->retryAfter = {};
    if (!wasPending || state->firstPendingAt.time_since_epoch().count() == 0) {
        state->firstPendingAt = now;
    }
    state->cv.notify_all();
    return state->requestedGen;
}

void Store::RetryFailed() {
    auto state = impl_;
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->readOnly || state->quit || !state->hasPending) return;
    const auto now = std::chrono::steady_clock::now();
    state->immediate = true;
    state->retryAfter = {};
    state->requestedAt = now;
    if (state->firstPendingAt.time_since_epoch().count() == 0) state->firstPendingAt = now;
    state->cv.notify_all();
}

bool Store::WaitForAttempt(std::uint64_t generation, std::chrono::milliseconds timeout) {
    auto state = impl_;
    std::unique_lock<std::mutex> lock(state->mutex);
    state->cv.wait_for(lock, timeout, [&] {
        return state->attemptedGen >= generation || state->quit;
    });
    return state->attemptedGen >= generation;
}

bool Store::SaveNow(const std::string& json, std::chrono::milliseconds timeout) {
    if (ReadOnly()) return true;
    const std::uint64_t generation = RequestSave(json, true);
    if (!WaitForAttempt(generation, timeout)) return false;
    auto state = impl_;
    std::lock_guard<std::mutex> lock(state->mutex);
    return state->succeededGen >= generation && !state->writeFailed;
}

void Store::Flush() {
    auto state = impl_;
    std::uint64_t target = 0;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->quit || state->readOnly) return;
        target = state->requestedGen;
        if (state->attemptedGen >= target) return;
    }
    WaitForAttempt(target, std::chrono::milliseconds(5000));
}

void Store::Shutdown() {
    auto state = impl_;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->quit = true;
    }
    state->cv.notify_all();
    {
        std::unique_lock<std::mutex> lock(state->mutex);
        state->cv.wait_for(lock, std::chrono::milliseconds(500), [&] { return state->workerExited; });
    }
    if (state->worker.joinable()) {
        bool exited = false;
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            exited = state->workerExited;
        }
        if (exited) state->worker.join();
        else state->worker.detach();
    }
}

bool Store::LastWriteFailed() const {
    auto state = impl_;
    std::lock_guard<std::mutex> lock(state->mutex);
    return state->writeFailed;
}

bool Store::Pending() const {
    auto state = impl_;
    std::lock_guard<std::mutex> lock(state->mutex);
    return state->hasPending || state->writing;
}

std::uint64_t Store::SucceededGeneration() const {
    auto state = impl_;
    std::lock_guard<std::mutex> lock(state->mutex);
    return state->succeededGen;
}

} // namespace tb
