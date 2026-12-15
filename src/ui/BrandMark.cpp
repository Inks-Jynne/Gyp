#include "BrandMark.h"

#include "app/Resource.h"

#include <wincodec.h>
#include <objbase.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <memory>
#include <mutex>
#include <vector>

namespace tb::ui {
namespace {

// Every frame of res/app.ico, in ascending pixel size. The resource id is the
// RCDATA entry that holds the same frame as a straight-alpha PNG.
struct Frame {
    int px;
    UINT resourceId;
};

constexpr Frame kFrames[] = {
    {16, IDR_BRAND_MARK_16},   {20, IDR_BRAND_MARK_20},   {24, IDR_BRAND_MARK_24},
    {32, IDR_BRAND_MARK_32},   {40, IDR_BRAND_MARK_40},   {48, IDR_BRAND_MARK_48},
    {64, IDR_BRAND_MARK_64},   {96, IDR_BRAND_MARK_96},   {128, IDR_BRAND_MARK_128},
    {256, IDR_BRAND_MARK_256},
};

constexpr int kFrameCount = static_cast<int>(std::size(kFrames));

// Premultiplied BGRA, top-down: exactly what ID2D1RenderTarget::CreateBitmap wants.
struct Pixels {
    int size = 0;
    std::vector<std::uint8_t> bgra;
};

// Decoded on first use from the RCDATA PNG. WIC converts the straight alpha of
// the PNG to premultiplied alpha, so no colour fringing appears at the edges.
std::shared_ptr<const Pixels> DecodeFrame(const Frame& frame) {
    HINSTANCE module = ::GetModuleHandleW(nullptr);
    if (!module) return nullptr;
    HRSRC resource = ::FindResourceW(module, MAKEINTRESOURCEW(frame.resourceId), RT_RCDATA);
    if (!resource) return nullptr;
    const DWORD byteCount = ::SizeofResource(module, resource);
    HGLOBAL handle = ::LoadResource(module, resource);
    const void* data = handle ? ::LockResource(handle) : nullptr;
    if (!data || byteCount == 0) return nullptr;

    Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
    if (FAILED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&wic))) ||
        !wic) {
        return nullptr;
    }
    Microsoft::WRL::ComPtr<IWICStream> stream;
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> decoded;
    Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
    if (FAILED(wic->CreateStream(&stream)) || !stream ||
        FAILED(stream->InitializeFromMemory(static_cast<BYTE*>(const_cast<void*>(data)), byteCount)) ||
        FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad,
                                            &decoder)) ||
        !decoder ||
        FAILED(decoder->GetFrame(0, &decoded)) || !decoded ||
        FAILED(wic->CreateFormatConverter(&converter)) || !converter ||
        FAILED(converter->Initialize(decoded.Get(), GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom))) {
        return nullptr;
    }

    UINT width = 0;
    UINT height = 0;
    if (FAILED(converter->GetSize(&width, &height)) || width != static_cast<UINT>(frame.px) ||
        height != static_cast<UINT>(frame.px)) {
        return nullptr;
    }
    auto pixels = std::make_shared<Pixels>();
    pixels->size = frame.px;
    pixels->bgra.resize(static_cast<size_t>(frame.px) * static_cast<size_t>(frame.px) * 4u);
    const UINT stride = static_cast<UINT>(frame.px) * 4u;
    if (FAILED(converter->CopyPixels(nullptr, stride, static_cast<UINT>(pixels->bgra.size()),
                                     pixels->bgra.data()))) {
        return nullptr;
    }
    return pixels;
}

std::shared_ptr<const Pixels> PixelsFor(int frameIndex) {
    static std::mutex mutex;
    static std::array<std::shared_ptr<const Pixels>, kFrameCount> cache;
    std::lock_guard<std::mutex> lock(mutex);
    if (!cache[static_cast<size_t>(frameIndex)]) {
        std::shared_ptr<const Pixels> decoded = DecodeFrame(kFrames[frameIndex]);
        if (decoded) cache[static_cast<size_t>(frameIndex)] = std::move(decoded);
    }
    return cache[static_cast<size_t>(frameIndex)];
}

// Smallest frame that covers the requested pixel size; the largest frame when
// the mark is displayed bigger than 256 px (for example at 200-400% DPI).
int FrameIndexFor(float neededPx) {
    for (int i = 0; i < kFrameCount; ++i) {
        if (static_cast<float>(kFrames[i].px) >= neededPx - 0.01f) return i;
    }
    return kFrameCount - 1;
}

} // namespace

void BrandMark::Reset() {
    bitmap_.Reset();
    target_ = nullptr;
    framePx_ = 0;
}

bool BrandMark::Draw(ID2D1RenderTarget* target, const D2D1_RECT_F& box) {
    if (!target) return false;
    const float width = box.right - box.left;
    const float height = box.bottom - box.top;
    const float side = std::min(width, height);
    if (!(side > 0.5f)) return false;

    // Device pixels covered by the box: D2D DIPs multiplied by the target's own
    // pixels-per-DIP. MainWindow draws at 96 DPI with coordinates already scaled,
    // the dialogs use the system DPI; both end up with real physical pixels here.
    const D2D1_SIZE_U pixelSize = target->GetPixelSize();
    const D2D1_SIZE_F dipSize = target->GetSize();
    float pixelsPerDip = 1.0f;
    if (pixelSize.width > 0 && pixelSize.height > 0 && dipSize.width > 0.0f && dipSize.height > 0.0f) {
        pixelsPerDip = std::min(static_cast<float>(pixelSize.width) / dipSize.width,
                                static_cast<float>(pixelSize.height) / dipSize.height);
    }
    const int frameIndex = FrameIndexFor(side * pixelsPerDip);
    const int framePx = kFrames[frameIndex].px;

    if (!bitmap_ || target_ != target || framePx_ != framePx) {
        bitmap_.Reset();
        framePx_ = 0;
        target_ = nullptr;
        const std::shared_ptr<const Pixels> pixels = PixelsFor(frameIndex);
        if (!pixels || pixels->bgra.empty()) return false;
        const D2D1_BITMAP_PROPERTIES properties = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
        if (FAILED(target->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(framePx), static_cast<UINT32>(framePx)),
                                        pixels->bgra.data(), static_cast<UINT32>(framePx) * 4u,
                                        &properties, &bitmap)) ||
            !bitmap) {
            return false;
        }
        bitmap_ = std::move(bitmap);
        target_ = target;
        framePx_ = framePx;
    }

    const float centreX = (box.left + box.right) * 0.5f;
    const float centreY = (box.top + box.bottom) * 0.5f;
    const D2D1_RECT_F destination = D2D1::RectF(centreX - side * 0.5f, centreY - side * 0.5f,
                                               centreX + side * 0.5f, centreY + side * 0.5f);
    target->DrawBitmap(bitmap_.Get(), destination, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    return true;
}

} // namespace tb::ui
