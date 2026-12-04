#include "Store.h"
#include "AppPaths.h"
#include "Utf.h"

#include <nlohmann/json.hpp>

#include <windows.h>

#include <cstdio>
#include <fstream>
#include <sstream>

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

    const int version = doc.value("version", Store::kFormatVersion);
    if (version > Store::kFormatVersion) {
        return ParseResult::TooNew;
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
    return ParseResult::Ok;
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

Store::Store() {
    worker_ = std::thread([this] { WorkerLoop(); });
}

Store::~Store() { Shutdown(); }

bool Store::Load(Model& model, LoadReport& report) {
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
            readOnly_ = true;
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
            if (report.tooNew) readOnly_ = true;
            report.detail = L"data.json 无法读取，已从 data.json.bak 恢复。";
            // Move the broken file out of the way and protect the verified
            // backup: the next save must not rotate the corrupt file into .bak.
            recoveredFromBackup_ = true;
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

bool Store::WriteAtomic(const std::string& json) {
    const std::wstring dir = paths::DataDir();
    if (!paths::EnsureDataDirs()) {
        writeFailed_.store(true, std::memory_order_relaxed);
        return false;
    }
    const std::wstring path = paths::JsonPath();
    const std::wstring tmp = path + L".tmp";
    const std::wstring bak = path + L".bak";

    HANDLE h = ::CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        writeFailed_.store(true, std::memory_order_relaxed);
        return false;
    }
    bool ok = true;
    DWORD written = 0;
    ok = ::WriteFile(h, json.data(), static_cast<DWORD>(json.size()), &written, nullptr) != FALSE &&
         written == json.size();
    if (ok) ok = ::FlushFileBuffers(h) != FALSE;
    ::CloseHandle(h);
    if (!ok) {
        ::DeleteFileW(tmp.c_str());
        writeFailed_.store(true, std::memory_order_relaxed);
        return false;
    }

    bool installed = false;
    if (recoveredFromBackup_) {
        // Keep the verified backup: replace the main file without touching .bak.
        installed = ::MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
        if (installed) recoveredFromBackup_ = false;
    } else {
        installed = ::ReplaceFileW(path.c_str(), tmp.c_str(), bak.c_str(),
                                   REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr) != FALSE;
        if (!installed) {
            installed = ::MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
        }
    }
    if (!installed) {
        ::DeleteFileW(tmp.c_str());
        writeFailed_.store(true, std::memory_order_relaxed);
        return false;
    }
    (void)dir;
    writeFailed_.store(false, std::memory_order_relaxed);
    return true;
}

void Store::RequestSave(std::string json) {
    if (readOnly_) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const bool wasPending = hasPending_;
        pending_ = std::move(json);
        hasPending_ = true;
        immediate_ = false;
        requestedAt_ = std::chrono::steady_clock::now();
        if (!wasPending) firstPendingAt_ = requestedAt_;
    }
    cv_.notify_all();
}

void Store::SaveNow(const std::string& json) {
    if (readOnly_) return;
    std::unique_lock<std::mutex> lock(mutex_);
    pending_ = json;
    hasPending_ = true;
    immediate_ = true;
    cv_.notify_all();
    cv_.wait(lock, [this] { return !hasPending_ && !writing_; });
}

void Store::Flush() {
    std::unique_lock<std::mutex> lock(mutex_);
    if (quit_) return;
    if (!hasPending_ && !writing_) return;
    immediate_ = true;
    cv_.notify_all();
    cv_.wait(lock, [this] { return !hasPending_ && !writing_; });
}

void Store::Shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (quit_) return;
        quit_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void Store::WorkerLoop() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        cv_.wait(lock, [this] { return quit_ || hasPending_; });
        if (quit_ && !hasPending_) return;

        if (!immediate_) {
            // Write no later than kMaxDelayMs after the *first* unsaved change, so
            // a stream of edits cannot postpone the save forever.
            auto deadline = requestedAt_ + std::chrono::milliseconds(kDebounceMs);
            if (firstPendingAt_.time_since_epoch().count() != 0) {
                const auto ceiling = firstPendingAt_ + std::chrono::milliseconds(kMaxDelayMs);
                if (ceiling < deadline) deadline = ceiling;
            }
            if (!quit_) {
                // Wakes early when a newer request arrives; loop and re-arm.
                if (cv_.wait_until(lock, deadline) != std::cv_status::timeout) {
                    if (quit_ && !hasPending_) return;
                    continue;
                }
            }
        }
        if (!hasPending_) continue;

        std::string job = std::move(pending_);
        hasPending_ = false;
        immediate_ = false;
        writing_ = true;
        lock.unlock();
        const bool written = WriteAtomic(job);
        lock.lock();
        writing_ = false;
        if (!written) {
            // Keep the snapshot so a later retry (or the next edit) can still save.
            if (!hasPending_) {
                pending_ = std::move(job);
                hasPending_ = true;
                immediate_ = false;
                requestedAt_ = std::chrono::steady_clock::now();
                if (firstPendingAt_.time_since_epoch().count() == 0) firstPendingAt_ = requestedAt_;
            }
            cv_.notify_all();
            // Back off before retrying so a read-only volume does not spin.
            cv_.wait_for(lock, std::chrono::milliseconds(2000),
                         [this] { return quit_ || immediate_; });
            continue;
        }
        firstPendingAt_ = {};
        cv_.notify_all();
    }
}

} // namespace tb