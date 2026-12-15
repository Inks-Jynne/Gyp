#pragma once
#include <windows.h>

#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/Types.h"

namespace tb {

// Raw icon pixels, premultiplied BGRA, top-down. Created on a worker thread,
// turned into a D2D bitmap on the UI thread.
struct IconPixels {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> bgra;
};

// Extracts icons off the UI thread with a disk + memory cache (7.3).
class IconLoader {
public:
    struct Request {
        std::wstring itemId;
        std::wstring kind;      // link | path
        std::wstring target;    // resolved path (may be empty)
        std::wstring linkPath;  // private .lnk copy for link items
        std::wstring iconPath;  // user override (.ico/.exe/.dll/.png), may be empty
        int px = 48;
    };

    IconLoader();
    ~IconLoader();

    IconLoader(const IconLoader&) = delete;
    IconLoader& operator=(const IconLoader&) = delete;

    void Start(HWND notifyWindow, UINT readyMessage);
    void Stop();

    // UI thread. Returns cached pixels, or nullptr while the extraction runs.
    // priority=true puts a request for a currently visible tile at the front of
    // the worker queue, ahead of background warm-up work for other items.
    std::shared_ptr<const IconPixels> Lookup(const Request& request, bool priority = false);

    // Drops memory + disk cache for an item (called when it is removed).
    void Forget(const std::wstring& itemId);

    // iconDip * dpi scale for the chosen tier, rounded up to the nearest cache
    // bucket. Reuses the itemId@px cache key and background extraction.
    static int BucketForScale(ShortcutIconSize size, float scale);

private:
    struct Job {
        Request request;
        std::wstring key;
        std::uint64_t version = 0;
    };

    void WorkerLoop();
    static std::wstring KeyFor(const Request& request);

    HWND notifyWindow_ = nullptr;
    UINT readyMessage_ = 0;
    std::vector<std::thread> workers_;

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Job> queue_;
    bool quit_ = false;

    std::unordered_map<std::wstring, std::shared_ptr<const IconPixels>> cache_;
    // key -> version of the extraction that currently owns the key. Forget()
    // erases it, so a decoder that finishes late can never re-install old pixels.
    std::unordered_map<std::wstring, std::uint64_t> inflight_;
    std::unordered_set<std::wstring> failed_;
    std::uint64_t versionCounter_ = 0;
};

} // namespace tb
