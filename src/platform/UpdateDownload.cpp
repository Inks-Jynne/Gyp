#include "UpdateDownload.h"

#include <winhttp.h>

#include <atomic>
#include <mutex>
#include <thread>

#include <shlobj.h>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace tb::platform {
namespace {

struct Job {
    std::mutex lock;
    std::atomic<bool> active{false};
    std::atomic<bool> finished{false};
    std::atomic<bool> failed{false};
    std::atomic<long long> received{0};
    std::atomic<long long> total{-1};
    std::wstring path;
    std::wstring error;
};

Job g_job;

std::wstring DownloadsDir() {
    PWSTR raw = nullptr;
    if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &raw)) && raw) {
        std::wstring dir(raw);
        ::CoTaskMemFree(raw);
        return dir;
    }
    if (raw) ::CoTaskMemFree(raw);
    wchar_t buffer[MAX_PATH]{};
    if (::GetTempPathW(MAX_PATH, buffer) > 0) return std::wstring(buffer);
    return L".";
}

void LogLine(const std::wstring& text) {
    wchar_t temp[MAX_PATH]{};
    if (::GetTempPathW(MAX_PATH, temp) == 0) return;
    const std::wstring path = std::wstring(temp) + L"gyp-update.log";
    HANDLE file = ::CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                                OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME now{};
    ::GetLocalTime(&now);
    wchar_t stamp[64]{};
    ::swprintf_s(stamp, L"[%02d:%02d:%02d] ", now.wHour, now.wMinute, now.wSecond);
    std::wstring line = std::wstring(stamp) + text + L"\r\n";
    const int bytes = ::WideCharToMultiByte(CP_UTF8, 0, line.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (bytes > 1) {
        std::string utf8(static_cast<size_t>(bytes - 1), 0);
        ::WideCharToMultiByte(CP_UTF8, 0, line.c_str(), -1, utf8.data(), bytes, nullptr, nullptr);
        DWORD written = 0;
        ::WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    }
    ::CloseHandle(file);
}

void Finish(bool ok, const std::wstring& message) {
    LogLine(ok ? L"finished" : (L"failed: " + message));
    {
        std::lock_guard<std::mutex> guard(g_job.lock);
        g_job.error = message;
    }
    g_job.failed.store(!ok);
    g_job.finished.store(ok);
    g_job.active.store(false);
}

void Run(std::wstring url, std::wstring fileName) {
    // Split https://host/path
    std::wstring rest = url;
    if (rest.rfind(L"https://", 0) == 0) {
        rest = rest.substr(8);
    } else if (rest.rfind(L"http://", 0) == 0) {
        rest = rest.substr(7);
    } else {
        Finish(false, L"\u4e0d\u652f\u6301\u7684\u4e0b\u8f7d\u5730\u5740");
        return;
    }
    const size_t slash = rest.find(L'/');
    if (slash == std::wstring::npos) {
        Finish(false, L"\u4e0b\u8f7d\u5730\u5740\u65e0\u6548");
        return;
    }
    const std::wstring host = rest.substr(0, slash);
    const std::wstring path = rest.substr(slash);

    HINTERNET session = ::WinHttpOpen(L"Gyp/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        Finish(false, L"\u65e0\u6cd5\u521d\u59cb\u5316\u7f51\u7edc\u7ec4\u4ef6");
        return;
    }
    ::WinHttpSetTimeouts(session, 8000, 8000, 10000, 60000);
    HINTERNET connect = ::WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = connect ? ::WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr,
                                                       WINHTTP_NO_REFERER,
                                                       WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                       WINHTTP_FLAG_SECURE)
                                : nullptr;
    // Release assets 302 to objects.githubusercontent.com; the default policy is
    // to refuse, which is exactly what broke the first attempt.
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    ::WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));

    const wchar_t* headers = L"User-Agent: Gyp\r\n";
    bool ok = request && ::WinHttpSendRequest(request, headers, static_cast<DWORD>(-1L),
                                              WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              ::WinHttpReceiveResponse(request, nullptr);
    if (!ok) {
        if (request) ::WinHttpCloseHandle(request);
        if (connect) ::WinHttpCloseHandle(connect);
        ::WinHttpCloseHandle(session);
        Finish(false, L"\u8fde\u63a5\u4e0b\u8f7d\u670d\u52a1\u5668\u5931\u8d25");
        return;
    }

    DWORD status = 0;
    DWORD size = sizeof(status);
    ::WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
        ::WinHttpCloseHandle(request);
        ::WinHttpCloseHandle(connect);
        ::WinHttpCloseHandle(session);
        Finish(false, L"\u4e0b\u8f7d\u5931\u8d25\uff08HTTP " + std::to_wstring(status) + L"\uff09");
        return;
    }

    wchar_t lengthText[64]{};
    DWORD lengthSize = sizeof(lengthText);
    long long total = -1;
    if (::WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                              lengthText, &lengthSize, WINHTTP_NO_HEADER_INDEX)) {
        total = _wtoi64(lengthText);
    }
    g_job.total.store(total);

    const std::wstring target = DownloadsDir() + L"\\" + fileName;
    HANDLE file = ::CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        ::WinHttpCloseHandle(request);
        ::WinHttpCloseHandle(connect);
        ::WinHttpCloseHandle(session);
        Finish(false, L"\u65e0\u6cd5\u5199\u5165\u4e0b\u8f7d\u76ee\u5f55");
        return;
    }

    long long received = 0;
    bool writeOk = true;
    bool readOk = true;
    for (;;) {
        DWORD available = 0;
        if (!::WinHttpQueryDataAvailable(request, &available)) {
            readOk = false;
            break;
        }
        if (available == 0) break;
        std::string chunk(available, 0);
        DWORD read = 0;
        if (!::WinHttpReadData(request, chunk.data(), available, &read) || read == 0) {
            readOk = false;
            break;
        }
        DWORD written = 0;
        if (!::WriteFile(file, chunk.data(), read, &written, nullptr) || written != read) {
            writeOk = false;
            break;
        }
        received += read;
        g_job.received.store(received);
    }
    ::CloseHandle(file);
    ::WinHttpCloseHandle(request);
    ::WinHttpCloseHandle(connect);
    ::WinHttpCloseHandle(session);

    if (!writeOk) {
        ::DeleteFileW(target.c_str());
        Finish(false, L"\u5199\u5165\u6587\u4ef6\u5931\u8d25");
        return;
    }
    // A dropped connection is not EOF: a short body must never be handed to the
    // unpacker as a finished archive.
    if (!readOk || received <= 0 || (total > 0 && received != total)) {
        ::DeleteFileW(target.c_str());
        Finish(false, L"\u4e0b\u8f7d\u4e0d\u5b8c\u6574\uff0c\u8bf7\u91cd\u8bd5");
        return;
    }
    {
        std::lock_guard<std::mutex> guard(g_job.lock);
        g_job.path = target;
    }
    Finish(true, std::wstring());
}

} // namespace

void StartUpdateDownload(const std::wstring& url, const std::wstring& fileName) {
    if (g_job.active.load()) return;
    {
        std::lock_guard<std::mutex> guard(g_job.lock);
        g_job.path.clear();
        g_job.error.clear();
    }
    g_job.received.store(0);
    g_job.total.store(-1);
    g_job.finished.store(false);
    g_job.failed.store(false);
    g_job.active.store(true);
    LogLine(L"start " + url);
    std::thread([url, fileName]() { Run(url, fileName); }).detach();
}

bool UpdateDownloadActive() { return g_job.active.load(); }
bool UpdateDownloadFinished() { return g_job.finished.load(); }
bool UpdateDownloadFailed() { return g_job.failed.load(); }

float UpdateDownloadProgress() {
    const long long total = g_job.total.load();
    if (total <= 0) return -1.0f;
    return static_cast<float>(g_job.received.load()) / static_cast<float>(total);
}

long long UpdateDownloadReceived() { return g_job.received.load(); }

std::wstring UpdateDownloadPath() {
    std::lock_guard<std::mutex> guard(g_job.lock);
    return g_job.path;
}

std::wstring UpdateDownloadError() {
    std::lock_guard<std::mutex> guard(g_job.lock);
    return g_job.error;
}

void ClearUpdateDownload() {
    {
        std::lock_guard<std::mutex> guard(g_job.lock);
        g_job.path.clear();
        g_job.error.clear();
    }
    g_job.finished.store(false);
    g_job.failed.store(false);
    g_job.received.store(0);
    g_job.total.store(-1);
}

} // namespace tb::platform
