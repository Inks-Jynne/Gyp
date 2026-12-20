#include "IconLoader.h"

#include "core/AppPaths.h"
#include "core/Types.h"
#include "core/Utf.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstring>
#include <iterator>

using Microsoft::WRL::ComPtr;

namespace tb {
namespace {

// ---------------------------------------------------------------------------
// WIC helpers (each worker keeps its own factory; WIC is not thread safe).
// ---------------------------------------------------------------------------

ComPtr<IWICImagingFactory> CreateWicFactory() {
    ComPtr<IWICImagingFactory> factory;
    ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                       IID_PPV_ARGS(&factory));
    return factory;
}

std::shared_ptr<IconPixels> PixelsFromWicBitmap(IWICImagingFactory* wic, IWICBitmapSource* source) {
    if (!wic || !source) return nullptr;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(wic->CreateFormatConverter(&converter))) return nullptr;
    if (FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom))) {
        return nullptr;
    }
    UINT width = 0;
    UINT height = 0;
    if (FAILED(converter->GetSize(&width, &height)) || width == 0 || height == 0) return nullptr;

    auto pixels = std::make_shared<IconPixels>();
    pixels->width = static_cast<int>(width);
    pixels->height = static_cast<int>(height);
    const UINT stride = width * 4;
    pixels->bgra.resize(static_cast<size_t>(stride) * height);
    if (FAILED(converter->CopyPixels(nullptr, stride, static_cast<UINT>(pixels->bgra.size()),
                                     pixels->bgra.data()))) {
        return nullptr;
    }
    return pixels;
}

std::shared_ptr<IconPixels> LoadPngFromDisk(IWICImagingFactory* wic, const std::wstring& path) {
    if (!wic || !paths::FileExists(path)) return nullptr;
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                              WICDecodeMetadataCacheOnDemand, &decoder))) {
        return nullptr;
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return nullptr;
    return PixelsFromWicBitmap(wic, frame.Get());
}

bool SavePngToDisk(IWICImagingFactory* wic, const std::wstring& path, const IconPixels& pixels) {
    if (!wic || pixels.width <= 0) return false;
    paths::EnsureDir(paths::IconsDir());

    ComPtr<IWICStream> stream;
    if (FAILED(wic->CreateStream(&stream))) return false;
    if (FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) return false;

    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))) return false;
    if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;

    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> props;
    if (FAILED(encoder->CreateNewFrame(&frame, &props))) return false;
    if (FAILED(frame->Initialize(props.Get()))) return false;
    if (FAILED(frame->SetSize(static_cast<UINT>(pixels.width), static_cast<UINT>(pixels.height)))) return false;

    // PNG wants straight (non premultiplied) alpha.
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppPBGRA;
    if (FAILED(frame->SetPixelFormat(&format))) return false;

    ComPtr<IWICBitmap> bitmap;
    const UINT stride = static_cast<UINT>(pixels.width) * 4;
    if (FAILED(wic->CreateBitmapFromMemory(static_cast<UINT>(pixels.width),
                                           static_cast<UINT>(pixels.height),
                                           GUID_WICPixelFormat32bppPBGRA, stride,
                                           static_cast<UINT>(pixels.bgra.size()),
                                           const_cast<BYTE*>(pixels.bgra.data()), &bitmap))) {
        return false;
    }
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(wic->CreateFormatConverter(&converter))) return false;
    if (FAILED(converter->Initialize(bitmap.Get(), format, WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom))) {
        return false;
    }
    if (FAILED(frame->WriteSource(converter.Get(), nullptr))) return false;
    if (FAILED(frame->Commit())) return false;
    if (FAILED(encoder->Commit())) return false;
    return true;
}

// ---------------------------------------------------------------------------
// Shell icon extraction
// ---------------------------------------------------------------------------

std::shared_ptr<IconPixels> PixelsFromHBITMAP(IWICImagingFactory* wic, HBITMAP bitmap) {
    if (!wic || !bitmap) return nullptr;
    ComPtr<IWICBitmap> wicBitmap;
    // IShellItemImageFactory hands back straight-alpha 32bpp BGRA. Treating it
    // as premultiplied clips anti-aliased edges to white (a visible white halo
    // around transparent icons). WIC premultiplies it correctly on the way to
    // the PBGRA icon surface.
    if (FAILED(wic->CreateBitmapFromHBITMAP(bitmap, nullptr, WICBitmapUseAlpha, &wicBitmap))) {
        return nullptr;
    }
    return PixelsFromWicBitmap(wic, wicBitmap.Get());
}

// Fallback for executables whose shell image lookup transiently fails (large
// Electron launchers have been observed returning no bitmap on a cold start):
// read the icon resource straight out of the file at the requested size.
std::shared_ptr<IconPixels> PixelsFromIconResource(IWICImagingFactory* wic,
                                                   const std::wstring& file, int px) {
    if (!wic || file.empty() || px <= 0 || !paths::FileExists(file)) return nullptr;
    HICON icon = nullptr;
    UINT iconId = 0;
    if (::PrivateExtractIconsW(file.c_str(), 0, px, px, &icon, &iconId, 1, 0) == 0 || !icon) {
        return nullptr;
    }
    std::shared_ptr<IconPixels> pixels;
    ComPtr<IWICBitmap> wicBitmap;
    if (SUCCEEDED(wic->CreateBitmapFromHICON(icon, &wicBitmap)) && wicBitmap) {
        pixels = PixelsFromWicBitmap(wic, wicBitmap.Get());
    }
    ::DestroyIcon(icon);
    return pixels;
}

HBITMAP ImageForParsingName(const std::wstring& path, int px) {
    if (path.empty()) return nullptr;
    ComPtr<IShellItemImageFactory> factory;
    if (FAILED(::SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&factory))) ||
        !factory) {
        return nullptr;
    }
    SIZE size{px, px};
    HBITMAP bitmap = nullptr;
    const HRESULT hr = factory->GetImage(size, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap);
    if (FAILED(hr)) return nullptr;
    return bitmap;
}

// Resolves the .lnk's target shell item so the icon has no shortcut overlay (7.3).
HBITMAP ImageForShortcut(const std::wstring& lnkPath, int px) {
    if (lnkPath.empty()) return nullptr;
    ComPtr<IShellLinkW> link;
    if (FAILED(::CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&link))) ||
        !link) {
        return nullptr;
    }
    ComPtr<IPersistFile> persist;
    if (FAILED(link.As(&persist)) || FAILED(persist->Load(lnkPath.c_str(), STGM_READ))) {
        return nullptr;
    }

    // 1) explicit custom icon location
    wchar_t iconPath[2048] = {};
    int iconIndex = 0;
    if (SUCCEEDED(link->GetIconLocation(iconPath, ARRAYSIZE(iconPath), &iconIndex)) &&
        iconPath[0] != L'\0' && paths::FileExists(iconPath)) {
        HBITMAP bitmap = ImageForParsingName(iconPath, px);
        if (bitmap) return bitmap;
    }

    // 2) the target shell item (no overlay)
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (SUCCEEDED(link->GetIDList(&pidl)) && pidl) {
        ComPtr<IShellItem> item;
        HBITMAP bitmap = nullptr;
        if (SUCCEEDED(::SHCreateItemFromIDList(pidl, IID_PPV_ARGS(&item))) && item) {
            ComPtr<IShellItemImageFactory> factory;
            if (SUCCEEDED(item.As(&factory)) && factory) {
                SIZE size{px, px};
                if (FAILED(factory->GetImage(size, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap))) {
                    bitmap = nullptr;
                }
            }
        }
        ::CoTaskMemFree(pidl);
        if (bitmap) return bitmap;
    }

    // 3) the shortcut file itself
    return ImageForParsingName(lnkPath, px);
}

bool HasImageExtension(const std::wstring& path) {
    const size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    std::wstring ext = path.substr(dot);
    ::CharLowerBuffW(ext.data(), static_cast<DWORD>(ext.size()));
    return ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".bmp" ||
           ext == L".gif";
}

// Decodes a plain image file (png/jpg/bmp) as the icon, scaled to the size the
// grid will draw: a 2048x2048 PNG shouldn't cost 16 MiB for a 48 px tile.
std::shared_ptr<IconPixels> PixelsFromImageFile(IWICImagingFactory* wic, const std::wstring& path,
                                               int px) {
    if (!wic || !paths::FileExists(path)) return nullptr;
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                              WICDecodeMetadataCacheOnDemand, &decoder))) {
        return nullptr;
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return nullptr;

    const int target = px > 0 ? px : 48;
    ComPtr<IWICBitmapScaler> scaler;
    if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) && scaler &&
        SUCCEEDED(scaler->Initialize(frame.Get(), static_cast<UINT>(target),
                                     static_cast<UINT>(target),
                                     WICBitmapInterpolationModeFant))) {
        return PixelsFromWicBitmap(wic, scaler.Get());
    }
    return PixelsFromWicBitmap(wic, frame.Get());
}

std::shared_ptr<IconPixels> ExtractIcon(const IconLoader::Request& request) {
    ComPtr<IWICImagingFactory> wic = CreateWicFactory();
    if (!wic) return nullptr;

    const std::wstring cachePath = paths::IconCachePath(request.itemId, request.px);
    if (auto cached = LoadPngFromDisk(wic.Get(), cachePath)) return cached;

    // User-picked icon wins over whatever the shell would return.
    if (!request.iconPath.empty() && paths::FileExists(request.iconPath)) {
        std::shared_ptr<IconPixels> custom;
        if (HasImageExtension(request.iconPath)) {
            custom = PixelsFromImageFile(wic.Get(), request.iconPath, request.px);
        } else {
            if (HBITMAP iconBitmap = ImageForParsingName(request.iconPath, request.px)) {
                custom = PixelsFromHBITMAP(wic.Get(), iconBitmap);
                ::DeleteObject(iconBitmap);
            }
        }
        if (custom) {
            return custom;
        }
    }

    HBITMAP bitmap = nullptr;
    if (request.kind == kKindLink) {
        bitmap = ImageForShortcut(request.linkPath, request.px);
        if (!bitmap && !request.target.empty()) bitmap = ImageForParsingName(request.target, request.px);
        if (!bitmap) bitmap = ImageForParsingName(request.linkPath, request.px);
    } else {
        bitmap = ImageForParsingName(request.target, request.px);
        if (!bitmap) bitmap = ImageForShortcut( request.target, request.px);
    }
    std::shared_ptr<IconPixels> pixels;
    if (bitmap) {
        pixels = PixelsFromHBITMAP(wic.Get(), bitmap);
        ::DeleteObject(bitmap);
    }
    if (!pixels && !request.iconPath.empty()) {
        pixels = PixelsFromIconResource(wic.Get(), request.iconPath, request.px);
    }
    if (!pixels && !request.target.empty()) {
        pixels = PixelsFromIconResource(wic.Get(), request.target, request.px);
    }
    if (!pixels && request.kind == kKindLink) {
        pixels = PixelsFromIconResource(wic.Get(), request.linkPath, request.px);
    }
    return pixels;
}

} // namespace

IconLoader::IconLoader() = default;

IconLoader::~IconLoader() { Stop(); }

void IconLoader::Start(HWND notifyWindow, UINT readyMessage) {
    notifyWindow_ = notifyWindow;
    readyMessage_ = readyMessage;
    if (!workers_.empty()) return;
    for (int i = 0; i < 2; ++i) workers_.emplace_back([this] { WorkerLoop(); });
}

void IconLoader::Stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
    }
    cv_.notify_all();
    for (auto& worker : workers_) {
        if (worker.joinable()) worker.join();
    }
    workers_.clear();
    std::lock_guard<std::mutex> lock(mutex_);
    cache_.clear();
    inflight_.clear();
    queue_.clear();
}

int IconLoader::BucketForScale(ShortcutIconSize size, float scale) {
    return ShortcutIconBucketFor(size, scale);
}

std::wstring IconLoader::KeyFor(const Request& request) {
    return request.itemId + L"@" + std::to_wstring(request.px);
}

std::shared_ptr<const IconPixels> IconLoader::Lookup(const Request& request, bool priority) {
    if (request.itemId.empty() || request.px <= 0) return nullptr;
    const std::wstring key = KeyFor(request);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = cache_.find(key);
        if (it != cache_.end()) return it->second;
        if (failed_.count(key) || inflight_.count(key)) return nullptr;
        const std::uint64_t version = ++versionCounter_;
        inflight_[key] = version;
        if (priority) queue_.push_front(Job{request, key, version});
        else queue_.push_back(Job{request, key, version});
    }
    cv_.notify_one();
    return nullptr;
}

void IconLoader::Forget(const std::wstring& itemId) {
    if (itemId.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const std::wstring prefix = itemId + L"@";
        for (auto it = cache_.begin(); it != cache_.end();) {
            it = (it->first.rfind(prefix, 0) == 0) ? cache_.erase(it) : std::next(it);
        }
        // A remembered failure would otherwise hide a newly-picked icon until the
        // process restarts.
        for (auto it = failed_.begin(); it != failed_.end();) {
            it = (it->rfind(prefix, 0) == 0) ? failed_.erase(it) : std::next(it);
        }
        for (auto it = inflight_.begin(); it != inflight_.end();) {
            it = (it->first.rfind(prefix, 0) == 0) ? inflight_.erase(it) : std::next(it);
        }
        for (int bucket : kShortcutIconBuckets) {
            const std::wstring path = paths::IconCachePath(itemId, bucket);
            ::DeleteFileW(path.c_str());
        }
    }
    const std::wstring pattern = paths::IconsDir() + L"\\" + itemId + L"@*.png";
    WIN32_FIND_DATAW fd{};
    HANDLE find = ::FindFirstFileW(pattern.c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            ::DeleteFileW((paths::IconsDir() + L"\\" + fd.cFileName).c_str());
        } while (::FindNextFileW(find, &fd));
        ::FindClose(find);
    }
}

void IconLoader::WorkerLoop() {
    const HRESULT comHr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this] { return quit_ || !queue_.empty(); });
            if (quit_) break;
            job = std::move(queue_.front());
            queue_.pop_front();
        }

        std::shared_ptr<IconPixels> pixels;
        try {
            pixels = ExtractIcon(job.request);
        } catch (...) {
            pixels = nullptr;
        }

        // The request may have been forgotten while it decoded (item removed or
        // its icon edited). In that case the result is stale: drop it without
        // touching the memory or disk cache the newer request will use.
        bool current = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto it = inflight_.find(job.key);
            current = it != inflight_.end() && it->second == job.version;
        }
        if (!current) continue;
        const std::wstring cachePath = paths::IconCachePath(job.request.itemId, job.request.px);
        if (pixels) {
            ComPtr<IWICImagingFactory> wic = CreateWicFactory();
            if (wic) SavePngToDisk(wic.Get(), cachePath, *pixels);
        }
        bool installed = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto it = inflight_.find(job.key);
            if (it != inflight_.end() && it->second == job.version) {
                inflight_.erase(it);
                if (pixels) {
                    cache_[job.key] = std::move(pixels);
                } else {
                    // Same item is not retried for the rest of this session.
                    failed_.insert(job.key);
                }
                installed = true;
            }
        }
        if (!installed) {
            // Invalidated while the PNG was encoding: never leave stale bytes in
            // the disk cache. (A newer request will write its own copy.)
            ::DeleteFileW(cachePath.c_str());
            continue;
        }
        if (notifyWindow_) ::PostMessageW(notifyWindow_, readyMessage_, 0, 0);
    }

    if (SUCCEEDED(comHr)) ::CoUninitialize();
}

} // namespace tb
