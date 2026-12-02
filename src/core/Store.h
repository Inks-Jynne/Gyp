#pragma once
#include "Model.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace tb {

struct LoadReport {
    bool loaded = false;      // something was read from disk
    bool usedBackup = false;  // data.json was unusable, .bak was used
    bool corrupt = false;     // nothing usable; started empty
    bool tooNew = false;      // file format version is newer than this build
    std::wstring detail;      // human readable reason for dialogs
    std::wstring corruptCopy; // path the broken file was renamed to
};

// JSON persistence with debounced background writes and atomic replace (6.3).
class Store {
public:
    static constexpr int kFormatVersion = 1;
    static constexpr int kDebounceMs = 500;
    // Continuous edits must still reach the disk: a pending change is written no
    // later than this, even while the debounce keeps being pushed back.
    static constexpr int kMaxDelayMs = 1200;

    Store();
    ~Store();

    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    bool Load(Model& model, LoadReport& report);
    static std::string Serialize(const Model& model);

    // Refuse to overwrite data written by a newer build (6.2).
    void SetReadOnly(bool value) { readOnly_ = value; }
    bool ReadOnly() const { return readOnly_; }

    void RequestSave(std::string json);  // debounced, asynchronous
    void SaveNow(const std::string& json); // synchronous, used on exit
    void Flush();                          // block until the queue is idle
    void Shutdown();

    bool LastWriteFailed() const { return writeFailed_.load(std::memory_order_relaxed); }

private:
    void WorkerLoop();
    bool WriteAtomic(const std::string& json);

    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::string pending_;
    bool hasPending_ = false;
    bool immediate_ = false;
    bool writing_ = false;
    bool quit_ = false;
    bool readOnly_ = false;
    std::atomic<bool> writeFailed_{false};
    std::chrono::steady_clock::time_point requestedAt_{};
    std::chrono::steady_clock::time_point firstPendingAt_{};
    bool recoveredFromBackup_ = false;  // first write must not rotate the .bak

public:
    bool RecoveredFromBackup() const { return recoveredFromBackup_; }
};

} // namespace tb
