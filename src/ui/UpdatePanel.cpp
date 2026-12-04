#include "UpdatePanel.h"

#include <d2d1.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <winhttp.h>

#include <memory>
#include <new>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <functional>
#include <string>
#include <thread>
#include <vector>
#include <wrl/client.h>

#include <nlohmann/json.hpp>

#include <windowsx.h>

#include "ui/TextFormats.h"
#include "ui/Theme.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "shell32.lib")

namespace tb::ui {
namespace {

using Microsoft::WRL::ComPtr;

constexpr float kWidth = 340.0f;
constexpr float kPadding = 22.0f;
constexpr float kButtonWidth = 92.0f;
constexpr float kButtonHeight = 30.0f;
constexpr float kButtonGap = 8.0f;
constexpr UINT kMsgResult = WM_APP + 41;

enum class Phase { Idle, Checking, UpToDate, Found, Failed };

constexpr int kHitNone = 0;
constexpr int kHitAction = 1;
constexpr int kHitClose = 2;
constexpr int kHitLink = 4;
constexpr float kTitleBar = 44.0f;
constexpr float kHeight = 300.0f;

struct Result {
    bool ok = false;
    std::wstring tag;
    std::wstring url;          // release page
    std::wstring notes;
    std::wstring assetUrl;     // zip asset, downloaded on demand
    std::wstring assetName;
    std::wstring error;
};

struct State {
    HWND hwnd = nullptr;
    const Theme* theme = nullptr;
    IDWriteFactory* dwrite = nullptr;
    float scale = 1.0f;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<IDWriteTextFormat> titleFormat;
    ComPtr<IDWriteTextFormat> bodyFormat;
    ComPtr<IDWriteTextFormat> smallFormat;
    ComPtr<IDWriteTextFormat> versionFormat;
    ComPtr<IDWriteTextFormat> buttonFormat;

    Phase phase = Phase::Idle;
    std::wstring currentVersion;
    std::wstring latestTag;
    std::wstring message;
    std::wstring notes;
    std::wstring url;
    int hover = 0;
    bool done = false;
    float appearAlpha = 0.0f;      // 0 -> 1 while the panel opens
    ULONGLONG appearTick = 0;
    float statusAlpha = 1.0f;      // re-fades whenever the state changes
    ULONGLONG statusTick = 0;
    std::wstring assetUrl;
    std::wstring assetName;
    std::function<void(const std::wstring&, const std::wstring&)> onDownload;
};

State g_state;
bool g_registered = false;

std::wstring CurrentVersion() {
#ifdef GYP_VERSION_STRING
    return GYP_VERSION_STRING;
#else
    return L"1.0.0";
#endif
}

std::vector<int> ParseVersion(const std::wstring& text) {
    std::vector<int> parts;
    int value = 0;
    bool any = false;
    for (wchar_t ch : text) {
        if (ch >= L'0' && ch <= L'9') {
            value = value * 10 + (ch - L'0');
            any = true;
        } else if (any) {
            parts.push_back(value);
            value = 0;
            any = false;
        }
    }
    if (any) parts.push_back(value);
    while (parts.size() < 3) parts.push_back(0);
    return parts;
}

bool IsNewer(const std::wstring& remote, const std::wstring& local) {
    const std::vector<int> a = ParseVersion(remote);
    const std::vector<int> b = ParseVersion(local);
    const size_t count = std::max(a.size(), b.size());
    for (size_t i = 0; i < count; ++i) {
        const int left = i < a.size() ? a[i] : 0;
        const int right = i < b.size() ? b[i] : 0;
        if (left != right) return left > right;
    }
    return false;
}

std::wstring Widen(const std::string& text) {
    if (text.empty()) return std::wstring();
    const int need = ::MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(need), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), need);
    return out;
}

std::string HttpGet(const std::wstring& host, const std::wstring& path, std::wstring& error) {
    std::string body;
    HINTERNET session = ::WinHttpOpen(L"Gyp/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        error = L"无法初始化网络组件";
        return body;
    }
    ::WinHttpSetTimeouts(session, 4000, 4000, 6000, 12000);

    HINTERNET connection = ::WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection) {
        error = L"无法连接更新服务器";
        ::WinHttpCloseHandle(session);
        return body;
    }

    HINTERNET request =
        ::WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request) {
        error = L"无法创建网络请求";
        ::WinHttpCloseHandle(connection);
        ::WinHttpCloseHandle(session);
        return body;
    }

    const wchar_t* headers = L"Accept: application/vnd.github+json\r\nUser-Agent: Gyp\r\n";
    const BOOL sent = ::WinHttpSendRequest(request, headers, static_cast<DWORD>(-1L),
                                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!sent || !::WinHttpReceiveResponse(request, nullptr)) {
        const DWORD code = ::GetLastError();
        error = (code == ERROR_WINHTTP_TIMEOUT) ? L"连接超时，请检查网络" : L"网络请求失败";
        ::WinHttpCloseHandle(request);
        ::WinHttpCloseHandle(connection);
        ::WinHttpCloseHandle(session);
        return body;
    }

    DWORD status = 0;
    DWORD size = sizeof(status);
    ::WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
        if (status == 404) {
            error = L"没有找到发布记录";
        } else if (status == 403 || status == 429) {
            error = L"请求过于频繁，请稍后再试";
        } else {
            error = L"服务器返回 " + std::to_wstring(status);
        }
        ::WinHttpCloseHandle(request);
        ::WinHttpCloseHandle(connection);
        ::WinHttpCloseHandle(session);
        return body;
    }

    for (;;) {
        DWORD available = 0;
        if (!::WinHttpQueryDataAvailable(request, &available) || available == 0) break;
        std::string chunk(available, 0);
        DWORD read = 0;
        if (!::WinHttpReadData(request, chunk.data(), available, &read) || read == 0) break;
        chunk.resize(read);
        body += chunk;
        if (body.size() > 512u * 1024u) break;
    }

    ::WinHttpCloseHandle(request);
    ::WinHttpCloseHandle(connection);
    ::WinHttpCloseHandle(session);
    return body;
}

// Like HttpGet, but keeps redirects disabled and returns the Location header:
// one request to github.com tells us the newest tag without touching the API.
std::string HttpGetRedirect(const std::wstring& host, const std::wstring& path,
                            std::wstring& error) {
    std::string location;
    HINTERNET session = ::WinHttpOpen(L"Gyp/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        error = L"无法初始化网络组件";
        return location;
    }
    ::WinHttpSetTimeouts(session, 4000, 4000, 6000, 12000);
    HINTERNET connection = ::WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = connection
                            ? ::WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr,
                                                   WINHTTP_NO_REFERER,
                                                   WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                   WINHTTP_FLAG_SECURE)
                            : nullptr;
    if (!request) {
        error = L"无法连接更新服务器";
        if (connection) ::WinHttpCloseHandle(connection);
        ::WinHttpCloseHandle(session);
        return location;
    }

    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    ::WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
    const wchar_t* headers = L"User-Agent: Gyp\r\n";
    const BOOL sent = ::WinHttpSendRequest(request, headers, static_cast<DWORD>(-1L),
                                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!sent || !::WinHttpReceiveResponse(request, nullptr)) {
        const DWORD code = ::GetLastError();
        error = (code == ERROR_WINHTTP_TIMEOUT) ? L"连接超时，请检查网络" : L"网络请求失败";
        ::WinHttpCloseHandle(request);
        ::WinHttpCloseHandle(connection);
        ::WinHttpCloseHandle(session);
        return location;
    }

    DWORD status = 0;
    DWORD size = sizeof(status);
    ::WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    if (status < 300 || status >= 400) {
        error = (status == 404) ? L"没有找到发布记录" : (L"服务器返回 " + std::to_wstring(status));
        ::WinHttpCloseHandle(request);
        ::WinHttpCloseHandle(connection);
        ::WinHttpCloseHandle(session);
        return location;
    }

    wchar_t buffer[1024]{};
    DWORD bufferSize = sizeof(buffer);
    if (::WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                              buffer, &bufferSize, WINHTTP_NO_HEADER_INDEX)) {
        std::string utf8;
        const int need = ::WideCharToMultiByte(CP_UTF8, 0, buffer, -1, nullptr, 0, nullptr, nullptr);
        if (need > 0) {
            utf8.resize(static_cast<size_t>(need - 1));
            ::WideCharToMultiByte(CP_UTF8, 0, buffer, -1, utf8.data(), need, nullptr, nullptr);
        }
        location = utf8;
    } else {
        error = L"无法获取最新版本信息";
    }

    ::WinHttpCloseHandle(request);
    ::WinHttpCloseHandle(connection);
    ::WinHttpCloseHandle(session);
    return location;
}

// Release notes, flattened for a compact panel.
std::wstring ShortNotes(const std::wstring& text, size_t limit) {
    std::wstring cleaned;
    for (wchar_t ch : text) {
        if (ch == L'\r' || ch == L'#' || ch == L'*' || ch == static_cast<wchar_t>(96)) continue;
        cleaned.push_back(ch);
    }
    if (cleaned.size() > limit) {
        cleaned.resize(limit);
        cleaned += L"\u2026";
    }
    return cleaned;
}

void FetchLatest(Result* result) {
    // github.com/releases/latest answers 302 to /releases/tag/<tag>. Reading that
    // Location header avoids the REST API, which is limited to 60 anonymous
    // requests per hour and was the reason repeated checks started failing.
    std::wstring error;
    const std::string location =
        HttpGetRedirect(L"github.com", L"/Inks-Jynne/Gyp/releases/latest", error);
    if (location.empty() || !error.empty()) {
        result->error = error.empty() ? L"没有收到数据" : error;
        return;
    }
    std::wstring tag = Widen(location);
    const size_t slash = tag.find_last_of(L'/');
    if (slash != std::wstring::npos) tag = tag.substr(slash + 1);
    if (tag.empty()) {
        result->error = L"无法解析最新版本号";
        return;
    }
    result->tag = tag;
    result->url = L"https://github.com/Inks-Jynne/Gyp/releases/tag/" + tag;
    std::wstring plain = tag;
    if (!plain.empty() && (plain[0] == L'v' || plain[0] == L'V')) plain = plain.substr(1);
    result->assetName = L"Gyp-" + plain + L"-win64.zip";
    result->assetUrl =
        L"https://github.com/Inks-Jynne/Gyp/releases/download/" + tag + L"/" + result->assetName;
    result->ok = true;
}

} // namespace
namespace {

D2D1_COLOR_F WithAlpha(const D2D1_COLOR_F& colour, float alpha) {
    return D2D1::ColorF(colour.r, colour.g, colour.b, alpha);
}

void EnsureTarget(State& state) {
    if (!state.hwnd) return;
    RECT client{};
    ::GetClientRect(state.hwnd, &client);
    const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(std::max<LONG>(1, client.right)),
                                         static_cast<UINT32>(std::max<LONG>(1, client.bottom)));
    if (!state.d2d) {
        ::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, state.d2d.GetAddressOf());
    }
    if (state.target) {
        const D2D1_SIZE_U current = state.target->GetPixelSize();
        if (current.width != size.width || current.height != size.height) {
            if (FAILED(state.target->Resize(&size))) state.target.Reset();
        }
        if (state.target) return;
    }
    if (!state.d2d) return;
    state.d2d->CreateHwndRenderTarget(D2D1::RenderTargetProperties(),
                                      D2D1::HwndRenderTargetProperties(state.hwnd, size),
                                      state.target.GetAddressOf());
}

D2D1_RECT_F CloseRect(const State& state) {
    RECT client{};
    ::GetClientRect(state.hwnd, &client);
    const float right = static_cast<float>(client.right) - 10.0f * state.scale;
    return D2D1::RectF(right - 30.0f * state.scale, 10.0f * state.scale, right,
                       40.0f * state.scale);
}

D2D1_RECT_F ActionRect(const State& state) {
    RECT client{};
    ::GetClientRect(state.hwnd, &client);
    const float width = 128.0f * state.scale;
    const float centre = static_cast<float>(client.right) * 0.5f;
    const float top = static_cast<float>(client.bottom) - 62.0f * state.scale;
    return D2D1::RectF(centre - width * 0.5f, top, centre + width * 0.5f,
                       top + 36.0f * state.scale);
}


// App-icon style mark: one gradient tile with a white two-plate glyph.
void DrawMark(ID2D1RenderTarget* target, float centreX, float centreY, float size) {
    const float left = centreX - size * 0.5f;
    const float top = centreY - size * 0.5f;
    const float radius = size * 0.28f;

    const D2D1_GRADIENT_STOP stops[2] = {
        {0.0f, D2D1::ColorF(0x6FA0FF)},
        {1.0f, D2D1::ColorF(0x2C5CE0)},
    };
    ComPtr<ID2D1GradientStopCollection> collection;
    ComPtr<ID2D1LinearGradientBrush> tile;
    if (SUCCEEDED(target->CreateGradientStopCollection(stops, 2, D2D1_GAMMA_2_2,
                                                       D2D1_EXTEND_MODE_CLAMP,
                                                       collection.GetAddressOf())) &&
        collection) {
        target->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(left, top),
                                                D2D1::Point2F(left, top + size)),
            collection.Get(), tile.GetAddressOf());
    }
    if (tile) {
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(left, top, left + size, top + size), radius, radius),
            tile.Get());
    }

    // Two plates in white, the same silhouette as the title-bar mark.
    const float plate = size * 0.34f;
    const float offset = size * 0.13f;
    const float plateRadius = size * 0.10f;
    const float group = plate + offset;
    const float x = centreX - group * 0.5f;
    const float y = centreY - group * 0.5f;
    ComPtr<ID2D1SolidColorBrush> soft;
    ComPtr<ID2D1SolidColorBrush> solid;
    target->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.55f), soft.GetAddressOf());
    target->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.95f), solid.GetAddressOf());
    if (soft) {
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x, y, x + plate, y + plate), plateRadius, plateRadius),
            soft.Get());
    }
    if (solid) {
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x + offset, y + offset, x + offset + plate,
                                          y + offset + plate),
                              plateRadius, plateRadius),
            solid.Get());
    }
}

void AdvanceFades(State& state) {
    const ULONGLONG now = ::GetTickCount64();
    bool running = false;
    if (state.appearAlpha < 1.0f) {
        const float t = std::clamp(static_cast<float>(now - state.appearTick) / 1000.0f / 0.16f,
                                   0.0f, 1.0f);
        state.appearAlpha = 1.0f - (1.0f - t) * (1.0f - t);
        if (t >= 1.0f) state.appearAlpha = 1.0f;
        else running = true;
    }
    if (state.statusAlpha < 1.0f) {
        const float t = std::clamp(static_cast<float>(now - state.statusTick) / 1000.0f / 0.14f,
                                   0.0f, 1.0f);
        state.statusAlpha = 1.0f - (1.0f - t) * (1.0f - t);
        if (t >= 1.0f) state.statusAlpha = 1.0f;
        else running = true;
    }
    if (running && state.hwnd) ::InvalidateRect(state.hwnd, nullptr, FALSE);
}

void Paint(State& state) {
    EnsureTarget(state);
    if (!state.target || !state.theme) return;
    AdvanceFades(state);

    ID2D1HwndRenderTarget* target = state.target.Get();
    target->BeginDraw();
    RECT client{};
    ::GetClientRect(state.hwnd, &client);
    const float width = static_cast<float>(client.right);
    const float height = static_cast<float>(client.bottom);
    const float scale = state.scale;
    const Theme& theme = *state.theme;

    const D2D1_COLOR_F panel = theme.glass ? theme.menuFill : theme.menuBackground;
    ComPtr<ID2D1SolidColorBrush> panelBrush, borderBrush, textBrush, secondaryBrush, accentBrush;
    target->CreateSolidColorBrush(panel, panelBrush.GetAddressOf());
    target->CreateSolidColorBrush(theme.menuBorder, borderBrush.GetAddressOf());
    target->CreateSolidColorBrush(theme.text, textBrush.GetAddressOf());
    target->CreateSolidColorBrush(theme.textSecondary, secondaryBrush.GetAddressOf());
    target->CreateSolidColorBrush(theme.accent, accentBrush.GetAddressOf());
    if (!panelBrush || !borderBrush || !textBrush || !secondaryBrush || !accentBrush) {
        target->EndDraw();
        return;
    }

    // Rounded card: the window frame itself is rounded on Windows 11, and the
    // artwork follows the same radius so both agree.
    const float cardRadius = 12.0f * scale;
    const D2D1_RECT_F card = D2D1::RectF(0.5f, 0.5f, width - 0.5f, height - 0.5f);
    target->Clear(panel);
    target->FillRoundedRectangle(D2D1::RoundedRect(card, cardRadius, cardRadius), panelBrush.Get());
    target->DrawRoundedRectangle(D2D1::RoundedRect(card, cardRadius, cardRadius), borderBrush.Get(),
                                 1.0f);

    Microsoft::WRL::ComPtr<ID2D1Layer> contentLayer;
    if (state.appearAlpha < 0.999f && SUCCEEDED(target->CreateLayer(&contentLayer)) &&
        contentLayer) {
        const float rise = (1.0f - state.appearAlpha) * 8.0f * scale;
        const D2D1_LAYER_PARAMETERS params = D2D1::LayerParameters(
            D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
            D2D1::Matrix3x2F::Translation(0.0f, rise), state.appearAlpha, nullptr,
            D2D1_LAYER_OPTIONS_NONE);
        target->PushLayer(params, contentLayer.Get());
    } else {
        contentLayer.Reset();
    }

    // --- title strip -------------------------------------------------------
    if (state.titleFormat) {
        target->DrawTextW(L"\u68c0\u67e5\u66f4\u65b0", 4, state.titleFormat.Get(),
                          D2D1::RectF(20.0f * scale, 14.0f * scale, width,
                                      14.0f * scale + 24.0f * scale),
                          textBrush.Get());
    }
    {
        const D2D1_RECT_F close = CloseRect(state);
        const float cx = (close.left + close.right) * 0.5f;
        const float cy = (close.top + close.bottom) * 0.5f;
        const float arm = 4.5f * scale;
        if (state.hover == kHitClose) {
            ComPtr<ID2D1SolidColorBrush> fill;
            target->CreateSolidColorBrush(WithAlpha(theme.hover, std::max(0.14f, theme.hover.a)),
                                          fill.GetAddressOf());
            if (fill) {
                target->FillRoundedRectangle(
                    D2D1::RoundedRect(close, 6.0f * scale, 6.0f * scale), fill.Get());
            }
        }
        ID2D1Brush* cross = (state.hover == kHitClose) ? textBrush.Get() : secondaryBrush.Get();
        target->DrawLine(D2D1::Point2F(cx - arm, cy - arm), D2D1::Point2F(cx + arm, cy + arm),
                         cross, 1.3f * scale);
        target->DrawLine(D2D1::Point2F(cx + arm, cy - arm), D2D1::Point2F(cx - arm, cy + arm),
                         cross, 1.3f * scale);
    }

    // --- centred content ---------------------------------------------------
    const float centreX = width * 0.5f;
    DrawMark(target, centreX, 88.0f * scale, 72.0f * scale);

    if (state.versionFormat) {
        const std::wstring label = L"\u7248\u672c " + state.currentVersion;
        ComPtr<IDWriteTextLayout> layout;
        if (state.dwrite &&
            SUCCEEDED(state.dwrite->CreateTextLayout(label.c_str(),
                                                     static_cast<UINT32>(label.size()),
                                                     state.versionFormat.Get(), width,
                                                     26.0f * scale, layout.GetAddressOf()))) {
            layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            target->DrawTextLayout(D2D1::Point2F(0.0f, 138.0f * scale), layout.Get(),
                                   textBrush.Get());
        }
    }

    // Status: plain centred text, no box - the panel is already quiet.
    if (!state.message.empty() && state.bodyFormat) {
        ComPtr<IDWriteTextLayout> layout;
        const float textWidth = width - 48.0f * scale;
        if (state.dwrite &&
            SUCCEEDED(state.dwrite->CreateTextLayout(state.message.c_str(),
                                                     static_cast<UINT32>(state.message.size()),
                                                     state.bodyFormat.Get(), textWidth,
                                                     24.0f * scale, layout.GetAddressOf()))) {
            layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            ID2D1Brush* statusBrush =
                (state.phase == Phase::Found) ? accentBrush.Get() : secondaryBrush.Get();
            target->DrawTextLayout(D2D1::Point2F((width - textWidth) * 0.5f, 170.0f * scale),
                                   layout.Get(), statusBrush);
        }
    }

    // Details live in the release page: one clickable line instead of a wall of text.
    if (state.phase == Phase::Found && !state.url.empty() && state.bodyFormat) {
        ComPtr<IDWriteTextLayout> layout;
        const float linkWidth = width - 48.0f * scale;
        const std::wstring text = L"\u67e5\u770b\u66f4\u65b0\u8be6\u60c5";
        if (SUCCEEDED(state.dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                                     state.bodyFormat.Get(), linkWidth,
                                                     24.0f * scale, layout.GetAddressOf()))) {
            layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            const D2D1_RECT_F linkRect =
                D2D1::RectF((width - linkWidth) * 0.5f, 194.0f * scale,
                            (width + linkWidth) * 0.5f, 216.0f * scale);
            if (state.hover == kHitLink) {
                ComPtr<ID2D1SolidColorBrush> fill;
                target->CreateSolidColorBrush(WithAlpha(theme.hover, std::max(0.12f, theme.hover.a)),
                                              fill.GetAddressOf());
                if (fill) {
                    target->FillRoundedRectangle(
                        D2D1::RoundedRect(linkRect, 5.0f * scale, 5.0f * scale), fill.Get());
                }
            }
            target->DrawTextLayout(D2D1::Point2F(linkRect.left, linkRect.top + 2.0f * scale),
                                   layout.Get(), accentBrush.Get());
            // Underline so it reads as a link, not as another status line.
            ComPtr<IDWriteTextLayout> measure;
            if (SUCCEEDED(state.dwrite->CreateTextLayout(text.c_str(),
                                                         static_cast<UINT32>(text.size()),
                                                         state.bodyFormat.Get(), linkWidth,
                                                         24.0f * scale, measure.GetAddressOf()))) {
                DWRITE_TEXT_METRICS metrics{};
                if (SUCCEEDED(measure->GetMetrics(&metrics))) {
                    const float lineLeft = (width - metrics.width) * 0.5f;
                    const float lineY = linkRect.top + metrics.height - 3.0f * scale;
                    target->DrawLine(D2D1::Point2F(lineLeft, lineY),
                                     D2D1::Point2F(lineLeft + metrics.width, lineY),
                                     accentBrush.Get(), 1.0f);
                }
            }
        }
    }

    // --- action button -----------------------------------------------------
    {
        const bool busy = (state.phase == Phase::Checking);
        // 状态 -> 文案: 检查中/正在检查, 最新/确认, 有新版本/更新至最新版, 失败/重新检查
        const wchar_t* label = L"\u68c0\u67e5\u66f4\u65b0";
        switch (state.phase) {
        case Phase::Checking: label = L"\u6b63\u5728\u68c0\u67e5"; break;      // 正在检查
        case Phase::UpToDate: label = L"\u786e\u8ba4"; break;                    // 确认
        case Phase::Found:    label = L"\u66f4\u65b0\u81f3\u6700\u65b0\u7248"; break;  // 更新至最新版
        case Phase::Failed:   label = L"\u91cd\u65b0\u68c0\u67e5"; break;      // 重新检查
        default: break;
        }
        const D2D1_RECT_F action = ActionRect(state);
        const float radius = 8.0f * scale;
        if (busy) {
            ComPtr<ID2D1SolidColorBrush> fill;
            target->CreateSolidColorBrush(WithAlpha(theme.hover, std::max(0.10f, theme.hover.a)),
                                          fill.GetAddressOf());
            if (fill) {
                target->FillRoundedRectangle(D2D1::RoundedRect(action, radius, radius),
                                             fill.Get());
            }
            target->DrawRoundedRectangle(D2D1::RoundedRect(action, radius, radius),
                                         borderBrush.Get(), 1.0f);
        } else {
            target->FillRoundedRectangle(D2D1::RoundedRect(action, radius, radius),
                                         accentBrush.Get());
            if (state.hover == kHitAction) {
                ComPtr<ID2D1SolidColorBrush> gloss;
                target->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.10f),
                                              gloss.GetAddressOf());
                if (gloss) {
                    target->FillRoundedRectangle(D2D1::RoundedRect(action, radius, radius),
                                                 gloss.Get());
                }
            }
        }
        if (state.buttonFormat) {
            target->DrawTextW(label, static_cast<UINT32>(::wcslen(label)),
                              state.buttonFormat.Get(), action,
                              busy ? secondaryBrush.Get() : panelBrush.Get());
        }
    }

    if (contentLayer) target->PopLayer();

    const HRESULT hr = target->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) state.target.Reset();
}

} // namespace
namespace {

void ConfigureFormats(State& state) {
    if (!state.dwrite) return;
    const std::wstring resolved = CurrentUiFamily();
    const wchar_t* family = resolved.empty() ? kUiFontFamily : resolved.c_str();
    const float scale = state.scale;
    state.dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                   15.0f * scale, L"zh-cn", state.titleFormat.GetAddressOf());
    state.dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                   12.5f * scale, L"zh-cn", state.bodyFormat.GetAddressOf());
    state.dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                   11.5f * scale, L"zh-cn", state.smallFormat.GetAddressOf());
    state.dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                   18.0f * scale, L"zh-cn", state.versionFormat.GetAddressOf());
    state.dwrite->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                   12.0f * scale, L"zh-cn", state.buttonFormat.GetAddressOf());
    if (state.titleFormat) state.titleFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    if (state.bodyFormat) state.bodyFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    if (state.smallFormat) {
        state.smallFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        state.smallFormat->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_PROPORTIONAL, 1.0f, 1.45f);
    }
    if (state.buttonFormat) {
        state.buttonFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        state.buttonFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        state.buttonFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
}

int HitTest(const State& state, POINT pt) {
    const D2D1_RECT_F close = CloseRect(state);
    if (static_cast<float>(pt.x) >= close.left && static_cast<float>(pt.x) <= close.right &&
        static_cast<float>(pt.y) >= close.top && static_cast<float>(pt.y) <= close.bottom) {
        return kHitClose;
    }
    if (state.phase == Phase::Found && !state.url.empty()) {
        RECT frame{};
        ::GetClientRect(state.hwnd, &frame);
        const float clientWidth = static_cast<float>(frame.right);
        const float linkWidth = clientWidth - 48.0f * state.scale;
        const D2D1_RECT_F linkRect =
            D2D1::RectF((clientWidth - linkWidth) * 0.5f, 194.0f * state.scale,
                        (clientWidth + linkWidth) * 0.5f, 216.0f * state.scale);
        if (static_cast<float>(pt.x) >= linkRect.left && static_cast<float>(pt.x) <= linkRect.right &&
            static_cast<float>(pt.y) >= linkRect.top && static_cast<float>(pt.y) <= linkRect.bottom) {
            return kHitLink;
        }
    }

    const D2D1_RECT_F action = ActionRect(state);
    if (static_cast<float>(pt.x) >= action.left && static_cast<float>(pt.x) <= action.right &&
        static_cast<float>(pt.y) >= action.top && static_cast<float>(pt.y) <= action.bottom) {
        return kHitAction;
    }
    return kHitNone;
}


void StartCheck() {
    if (g_state.phase == Phase::Checking) return;
    g_state.phase = Phase::Checking;
    g_state.message = L"\u6b63\u5728\u68c0\u67e5\u2026";
    g_state.notes.clear();
    if (g_state.hwnd) ::InvalidateRect(g_state.hwnd, nullptr, FALSE);
    const HWND panel = g_state.hwnd;
    std::thread([panel]() {
        Result* result = new (std::nothrow) Result();
        if (!result) return;
        FetchLatest(result);
        if (panel && ::IsWindow(panel)) {
            ::PostMessageW(panel, kMsgResult, 0, reinterpret_cast<LPARAM>(result));
        } else {
            delete result;
        }
    }).detach();
}

void OpenPage() {
    if (g_state.url.empty()) return;
    ::ShellExecuteW(g_state.hwnd, L"open", g_state.url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

LRESULT CALLBACK PanelProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCCALCSIZE:
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        ::BeginPaint(hwnd, &ps);
        Paint(g_state);
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        const int hover = HitTest(g_state, pt);
        if (hover != g_state.hover) {
            g_state.hover = hover;
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            ::TrackMouseEvent(&track);
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (g_state.hover != 0) {
            g_state.hover = 0;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            ::SetCursor(::LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONUP: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        switch (HitTest(g_state, pt)) {
        case kHitAction:
            switch (g_state.phase) {
            case Phase::Found:
                // Download, then get out of the way: progress lives in the main window.
                if (!g_state.assetUrl.empty() && g_state.onDownload) {
                    g_state.onDownload(g_state.assetUrl, g_state.assetName);
                    g_state.done = true;
                } else {
                    OpenPage();
                }
                break;
            case Phase::UpToDate:
                g_state.done = true;
                break;
            case Phase::Failed:
                StartCheck();
                break;
            default:
                break;  // 正在检查 / 初始: nothing to do
            }
            return 0;
        case kHitLink:
            OpenPage();
            return 0;
        case kHitClose:
            g_state.done = true;
            return 0;
        default:
            break;
        }
        return 0;
    }
    case WM_NCHITTEST: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ::ScreenToClient(hwnd, &pt);
        if (HitTest(g_state, pt) != kHitNone) return HTCLIENT;
        return HTCAPTION;  // free dragging, no resize borders
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE || wParam == VK_RETURN) g_state.done = true;
        return 0;
    case kMsgResult: {
        std::unique_ptr<Result> result(reinterpret_cast<Result*>(lParam));
        if (!result) return 0;
        if (!result->ok) {
            g_state.phase = Phase::Failed;
            g_state.message = L"\u68c0\u67e5\u5931\u8d25\uff1a" + result->error;
        } else {
            g_state.latestTag = result->tag;
            g_state.url = result->url;
            g_state.notes = result->notes;
            g_state.assetUrl = result->assetUrl;
            g_state.assetName = result->assetName;
            if (IsNewer(result->tag, g_state.currentVersion)) {
                g_state.phase = Phase::Found;
                g_state.message = L"\u53d1\u73b0\u65b0\u7248\u672c " + result->tag;
            } else {
                g_state.phase = Phase::UpToDate;
                g_state.message = L"\u5df2\u662f\u6700\u65b0\u7248\u672c\uff08" +
                                   result->tag + L"\uff09";
            }
        }
        g_state.statusAlpha = 0.35f;
        g_state.statusTick = ::GetTickCount64();

        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_CLOSE:
        g_state.done = true;
        return 0;
    default:
        break;
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

void ShowUpdatePanel(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                     std::function<void(const std::wstring&, const std::wstring&)> onDownload) {
    HINSTANCE instance = reinterpret_cast<HINSTANCE>(::GetModuleHandleW(nullptr));
    if (!g_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = PanelProc;
        wc.hInstance = instance;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"Gyp.UpdatePanel";
        ::RegisterClassExW(&wc);
        g_registered = true;
    }

    g_state = State();
    g_state.theme = &theme;
    g_state.scale = scale;
    g_state.dwrite = dwrite;
    g_state.currentVersion = CurrentVersion();
    g_state.onDownload = std::move(onDownload);

    const float width = kWidth * scale;
    const float height = kHeight * scale;
    RECT ownerRect{};
    if (owner) ::GetWindowRect(owner, &ownerRect);
    const int left = ownerRect.left + static_cast<int>(((ownerRect.right - ownerRect.left) - width) / 2);
    const int top = ownerRect.top + static_cast<int>(((ownerRect.bottom - ownerRect.top) - height) / 2);

    HWND hwnd = ::CreateWindowExW(WS_EX_DLGMODALFRAME, L"Gyp.UpdatePanel", L"\u68c0\u67e5\u66f4\u65b0",
                                  WS_POPUP, left, top, static_cast<int>(width),
                                  static_cast<int>(height), owner, nullptr, instance, nullptr);
    if (!hwnd) return;

    g_state.hwnd = hwnd;
    ConfigureFormats(g_state);

    // Windows 11 rounds the frame; older builds simply keep the square edge.
    const int corner = 2;  // DWMWCP_ROUND
    ::DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner,
                            sizeof(corner));
    ::ShowWindow(hwnd, SW_SHOW);
    ::UpdateWindow(hwnd);
    ::SetForegroundWindow(hwnd);
    g_state.appearTick = ::GetTickCount64();
    g_state.statusTick = g_state.appearTick;
    StartCheck();  // asking for the panel is asking for the check

    MSG msg{};
    while (!g_state.done && ::IsWindow(hwnd)) {
        const BOOL got = ::GetMessageW(&msg, nullptr, 0, 0);
        if (got <= 0) break;
        if (!::IsDialogMessageW(hwnd, &msg)) {
            ::TranslateMessage(&msg);
            ::DispatchMessageW(&msg);
        }
    }

    g_state.hwnd = nullptr;
    ::DestroyWindow(hwnd);
}

} // namespace tb::ui
