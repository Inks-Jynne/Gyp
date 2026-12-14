#pragma once
#include "Model.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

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
// The UI thread never waits for the disk except for a bounded, best-effort
// flush while exiting. A failed write is a completed attempt, not a hang: the
// latest snapshot stays pending and is retried with a backoff until it lands.
class Store {
public:
    static constexpr int kFormatVersion = 1;
    static constexpr int kDebounceMs = 500;
    static constexpr int kMaxDelayMs = 1200;
    static constexpr int kRetryMs = 1500;
    static constexpr int kDefaultExitTimeoutMs = 900;

    Store();
    ~Store();

    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    bool Load(Model& model, LoadReport& report);
    static std::string Serialize(const Model& model);

    // Refuse to overwrite data written by a newer build (6.2).
    void SetReadOnly(bool value);
    bool ReadOnly() const;

    // Queue a snapshot for writing. Never blocks on the disk. `urgent` skips
    // the debounce; the returned number identifies this snapshot.
    std::uint64_t RequestSave(std::string json, bool urgent = false);
    // Ask the worker to retry a failed snapshot immediately (same snapshot).
    void RetryFailed();
    // Wait until the given snapshot has been attempted (succeeded OR failed).
    bool WaitForAttempt(std::uint64_t generation, std::chrono::milliseconds timeout);
    // Best-effort synchronous save with an upper bound; true only on success.
    bool SaveNow(const std::string& json,
                 std::chrono::milliseconds timeout = std::chrono::milliseconds(kDefaultExitTimeoutMs));
    // Waits (bounded) for the latest requested snapshot to be attempted.
    void Flush();
    // Stops the worker. Bounded: if a write hangs inside the OS the thread is
    // detached and finishes on its own without touching the Store object.
    void Shutdown();

    bool LastWriteFailed() const;
    bool Pending() const;
    std::uint64_t SucceededGeneration() const;

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace tb
