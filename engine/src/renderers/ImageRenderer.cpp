#include "renderers/ImageRenderer.h"
#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace wcc {

using Microsoft::WRL::ComPtr;

namespace {

bool ReadMetaUInt(IWICMetadataQueryReader* reader, const wchar_t* query, UINT& outVal) {
    if (!reader) return false;
    PROPVARIANT pv;
    PropVariantInit(&pv);
    bool ok = false;
    if (SUCCEEDED(reader->GetMetadataByName(query, &pv))) {
        if (pv.vt == VT_UI2) { outVal = pv.uiVal; ok = true; }
        else if (pv.vt == VT_UI1) { outVal = pv.bVal; ok = true; }
        else if (pv.vt == VT_UI4) { outVal = pv.ulVal; ok = true; }
    }
    PropVariantClear(&pv);
    return ok;
}

} // namespace

ImageRenderer::ImageRenderer() = default;

ImageRenderer::~ImageRenderer() {
    Stop();
}

bool ImageRenderer::LoadImageFrames(const std::wstring& filePath) {
    ComPtr<IWICImagingFactory> wicFactory;
    HRESULT hr = CoCreateInstance(
        CLSID_WICImagingFactory,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&wicFactory)
    );
    if (FAILED(hr)) {
        Logger::Error("ImageRenderer: CoCreateInstance(WICImagingFactory) failed, hr=" + std::to_string(hr));
        return false;
    }

    ComPtr<IWICBitmapDecoder> decoder;
    hr = wicFactory->CreateDecoderFromFilename(
        filePath.c_str(),
        nullptr,
        GENERIC_READ,
        WICDecodeMetadataCacheOnLoad,
        &decoder
    );
    if (FAILED(hr)) {
        Logger::Error("ImageRenderer: CreateDecoderFromFilename failed for " + WideToUtf8(filePath));
        return false;
    }

    UINT frameCount = 0;
    hr = decoder->GetFrameCount(&frameCount);
    if (FAILED(hr) || frameCount == 0) {
        Logger::Error("ImageRenderer: Image has 0 frames.");
        return false;
    }

    // Check GIF global logical screen dimensions if present
    UINT logicalW = 0, logicalH = 0;
    ComPtr<IWICMetadataQueryReader> globalMeta;
    if (SUCCEEDED(decoder->GetMetadataQueryReader(&globalMeta)) && globalMeta) {
        ReadMetaUInt(globalMeta.Get(), L"/logscrdesc/Width", logicalW);
        ReadMetaUInt(globalMeta.Get(), L"/logscrdesc/Height", logicalH);
    }

    // Fallback to frame 0 size if no global logical screen size
    ComPtr<IWICBitmapFrameDecode> firstFrame;
    if (FAILED(decoder->GetFrame(0, &firstFrame))) return false;
    UINT f0w = 0, f0h = 0;
    firstFrame->GetSize(&f0w, &f0h);
    canvasWidth_ = (logicalW > 0) ? logicalW : f0w;
    canvasHeight_ = (logicalH > 0) ? logicalH : f0h;
    if (canvasWidth_ == 0 || canvasHeight_ == 0) return false;

    constexpr size_t decodedBudget = 1024ull * 1024 * 1024;
    if (canvasWidth_ > decodedBudget / 4 / canvasHeight_) return false;
    const size_t canvasBytes = static_cast<size_t>(canvasWidth_) * canvasHeight_ * 4;
    if (static_cast<size_t>(frameCount) + 3 > decodedBudget / canvasBytes) {
        Logger::Error("Animated image exceeds the 1 GiB decoded frame budget.");
        return false;
    }
    std::vector<uint8_t> canvas(canvasBytes, 0);
    std::vector<uint8_t> prevCanvas; // Allocated only for disposal method 3.

    frames_.clear();
    frames_.reserve(frameCount);

    for (UINT i = 0; i < frameCount; ++i) {
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(i, &frame))) continue;

        UINT fw = 0, fh = 0;
        frame->GetSize(&fw, &fh);
        if (fw == 0 || fh == 0 || fw > canvasWidth_ || fh > canvasHeight_) continue;

        UINT left = 0, top = 0, delayCs = 10, disposal = 0;
        ComPtr<IWICMetadataQueryReader> frameMeta;
        if (SUCCEEDED(frame->GetMetadataQueryReader(&frameMeta)) && frameMeta) {
            ReadMetaUInt(frameMeta.Get(), L"/imgdesc/Left", left);
            ReadMetaUInt(frameMeta.Get(), L"/imgdesc/Top", top);
            if (!ReadMetaUInt(frameMeta.Get(), L"/grctlext/Delay", delayCs)) {
                delayCs = 10;
            }
            ReadMetaUInt(frameMeta.Get(), L"/grctlext/Disposal", disposal);
        }

        // Convert frame to 32bpp PBGRA (Direct2D native format)
        ComPtr<IWICFormatConverter> converter;
        hr = wicFactory->CreateFormatConverter(&converter);
        if (FAILED(hr)) continue;

        hr = converter->Initialize(
            frame.Get(),
            GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeMedianCut
        );
        if (FAILED(hr)) continue;

        std::vector<uint8_t> rawFrame(static_cast<size_t>(fw) * fh * 4);
        hr = converter->CopyPixels(nullptr, fw * 4, static_cast<UINT>(rawFrame.size()), rawFrame.data());
        if (FAILED(hr)) continue;

        if (disposal == 3) {
            prevCanvas = canvas;
        }

        // Alpha-blend frame onto canvas (for static single-frame or frame 0, direct copy)
        if (frameCount == 1 && fw == canvasWidth_ && fh == canvasHeight_) {
            canvas = std::move(rawFrame);
        } else {
            for (UINT y = 0; y < fh; ++y) {
                UINT dy = top + y;
                if (dy >= canvasHeight_) break;
                for (UINT x = 0; x < fw; ++x) {
                    UINT dx = left + x;
                    if (dx >= canvasWidth_) break;
                    const size_t srcIdx = (static_cast<size_t>(y) * fw + x) * 4;
                    const size_t dstIdx = (static_cast<size_t>(dy) * canvasWidth_ + dx) * 4;
                    uint8_t sa = rawFrame[srcIdx + 3];
                    if (sa == 255) {
                        std::memcpy(&canvas[dstIdx], &rawFrame[srcIdx], 4);
                    } else if (sa > 0) {
                        uint8_t invA = static_cast<uint8_t>(255 - sa);
                        canvas[dstIdx + 0] = static_cast<uint8_t>(std::min(255, rawFrame[srcIdx + 0] + (canvas[dstIdx + 0] * invA) / 255));
                        canvas[dstIdx + 1] = static_cast<uint8_t>(std::min(255, rawFrame[srcIdx + 1] + (canvas[dstIdx + 1] * invA) / 255));
                        canvas[dstIdx + 2] = static_cast<uint8_t>(std::min(255, rawFrame[srcIdx + 2] + (canvas[dstIdx + 2] * invA) / 255));
                        canvas[dstIdx + 3] = static_cast<uint8_t>(std::min(255, sa + (canvas[dstIdx + 3] * invA) / 255));
                    }
                }
            }
        }

        DecodedFrame df;
        df.bgra = canvas;
        // Standard GIF browser convention: delay 0 or 1 centisecond -> 100ms, else delayCs * 10ms
        df.delayMs = (delayCs < 2) ? 100 : (delayCs * 10);
        frames_.push_back(std::move(df));

        // Apply disposal for next frame
        if (frameCount > 1) {
            if (disposal == 2) {
                // Restore frame rect to transparent background
                for (UINT y = 0; y < fh; ++y) {
                    UINT dy = top + y;
                    if (dy >= canvasHeight_) break;
                    UINT clearW = std::min(fw, canvasWidth_ - std::min(left, canvasWidth_));
                    if (clearW > 0) {
                        const size_t dstIdx = (static_cast<size_t>(dy) * canvasWidth_ + left) * 4;
                        std::memset(&canvas[dstIdx], 0, clearW * 4);
                    }
                }
            } else if (disposal == 3) {
                canvas = prevCanvas;
            }
        }
    }

    Logger::Info("ImageRenderer loaded " + std::to_string(frames_.size()) + " frame(s) " +
                 std::to_string(canvasWidth_) + "x" + std::to_string(canvasHeight_) +
                 " from " + WideToUtf8(filePath));
    return !frames_.empty();
}

bool ImageRenderer::EnsureRenderTargetLocked() {
    if (renderTarget_) return true;
    if (!hostHwnd_ || !IsWindow(hostHwnd_)) return false;

    if (!d2dFactory_) {
        HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, d2dFactory_.GetAddressOf());
        if (FAILED(hr)) {
            Logger::Error("ImageRenderer: D2D1CreateFactory failed, hr=" + std::to_string(hr));
            return false;
        }
    }

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)
    );
    D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
        hostHwnd_,
        D2D1::SizeU(static_cast<UINT32>(width_), static_cast<UINT32>(height_)),
        D2D1_PRESENT_OPTIONS_IMMEDIATELY
    );

    HRESULT hr = d2dFactory_->CreateHwndRenderTarget(rtProps, hwndProps, &renderTarget_);
    if (FAILED(hr)) {
        Logger::Error("ImageRenderer: CreateHwndRenderTarget failed, hr=" + std::to_string(hr));
        return false;
    }

    bitmap_.Reset();
    return true;
}

void ImageRenderer::DrawFrameLocked(size_t frameIdx) {
    if (frames_.empty() || !EnsureRenderTargetLocked()) return;
    frameIdx = frameIdx % frames_.size();

    if (!bitmap_) {
        D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)
        );
        HRESULT hr = renderTarget_->CreateBitmap(
            D2D1::SizeU(canvasWidth_, canvasHeight_),
            frames_[frameIdx].bgra.data(),
            canvasWidth_ * 4,
            bmpProps,
            &bitmap_
        );
        if (FAILED(hr) || !bitmap_) return;
    } else if (FAILED(bitmap_->CopyFromMemory(nullptr, frames_[frameIdx].bgra.data(), canvasWidth_ * 4))) {
        bitmap_.Reset();
        return;
    }

    D2D1_SIZE_F rtSize = renderTarget_->GetSize();
    D2D1_RECT_F dstRect = D2D1::RectF(0.0f, 0.0f, rtSize.width, rtSize.height);
    D2D1_RECT_F srcRect = D2D1::RectF(0.0f, 0.0f, static_cast<float>(canvasWidth_), static_cast<float>(canvasHeight_));

    ScaleMode mode = scaleMode_.load();
    if (canvasWidth_ > 0 && canvasHeight_ > 0 && rtSize.width > 0 && rtSize.height > 0) {
        float imgAspect = static_cast<float>(canvasWidth_) / static_cast<float>(canvasHeight_);
        float rtAspect = rtSize.width / rtSize.height;

        if (mode == ScaleMode::Fill) {
            if (imgAspect > rtAspect) {
                float cropW = static_cast<float>(canvasHeight_) * rtAspect;
                float margin = (static_cast<float>(canvasWidth_) - cropW) * 0.5f;
                srcRect = D2D1::RectF(margin, 0.0f, margin + cropW, static_cast<float>(canvasHeight_));
            } else {
                float cropH = static_cast<float>(canvasWidth_) / rtAspect;
                float margin = (static_cast<float>(canvasHeight_) - cropH) * 0.5f;
                srcRect = D2D1::RectF(0.0f, margin, static_cast<float>(canvasWidth_), margin + cropH);
            }
        } else if (mode == ScaleMode::Fit) {
            if (imgAspect > rtAspect) {
                float fitH = rtSize.width / imgAspect;
                float top = (rtSize.height - fitH) * 0.5f;
                dstRect = D2D1::RectF(0.0f, top, rtSize.width, top + fitH);
            } else {
                float fitW = rtSize.height * imgAspect;
                float left = (rtSize.width - fitW) * 0.5f;
                dstRect = D2D1::RectF(left, 0.0f, left + fitW, rtSize.height);
            }
        }
    }

    renderTarget_->BeginDraw();
    renderTarget_->Clear(D2D1::ColorF(D2D1::ColorF::Black));
    renderTarget_->DrawBitmap(
        bitmap_.Get(),
        dstRect,
        1.0f,
        D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
        srcRect
    );
    HRESULT hr = renderTarget_->EndDraw();
    if (SUCCEEDED(hr)) ready_.store(true);
    if (hr == D2DERR_RECREATE_TARGET) {
        renderTarget_.Reset();
        bitmap_.Reset();
    }
}

void ImageRenderer::AnimLoop() {
    while (running_.load()) {
        UINT delayMs = 100;
        {
            std::lock_guard<std::mutex> lock(renderMutex_);
            if (!frames_.empty()) {
                DrawFrameLocked(currentFrame_);
                delayMs = frames_[currentFrame_].delayMs;
                if (!paused_.load() && frames_.size() > 1) {
                    currentFrame_ = (currentFrame_ + 1) % frames_.size();
                }
            }
        }

        DWORD waitTime = (frames_.size() <= 1 || paused_.load()) ? INFINITE : delayMs;
        if (wakeEvent_) {
            WaitForSingleObject(wakeEvent_, waitTime);

        } else {
            break;
        }
    }
}

bool ImageRenderer::Start(HWND hostHwnd, const WallpaperItem& item, const RendererConfig& config) {
    Stop();

    std::filesystem::path imgPath = Utf8ToWide(item.localPath);
    std::error_code ec;
    if (!std::filesystem::exists(imgPath, ec)) {
        Logger::Error("ImageRenderer: File not found: " + item.localPath);
        return false;
    }

    hostHwnd_ = hostHwnd;
    width_ = std::max(1, config.width);
    height_ = std::max(1, config.height);
    scaleMode_.store(config.scaleMode);
    paused_.store(false);
    ready_.store(false);
    currentFrame_ = 0;

    if (!LoadImageFrames(imgPath.wstring())) {
        return false;
    }

    if (frames_.size() > 1 && !timerPeriodActive_) {
        timerPeriodActive_ = timeBeginPeriod(1) == TIMERR_NOERROR;
    }
    wakeEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!wakeEvent_) return false;
    running_.store(true);
    animThread_ = std::thread(&ImageRenderer::AnimLoop, this);
    return true;
}

void ImageRenderer::Stop() {
    running_.store(false);
    if (wakeEvent_) {
        SetEvent(wakeEvent_);
    }
    if (animThread_.joinable()) {
        animThread_.join();
    }
    if (wakeEvent_) {
        CloseHandle(wakeEvent_);
        wakeEvent_ = nullptr;
    }
    if (timerPeriodActive_) {
        timeEndPeriod(1);
        timerPeriodActive_ = false;
    }

    std::lock_guard<std::mutex> lock(renderMutex_);
    bitmap_.Reset();
    renderTarget_.Reset();
    frames_.clear();
    hostHwnd_ = nullptr;
}

void ImageRenderer::Pause() {
    paused_.store(true);
    if (timerPeriodActive_) { timeEndPeriod(1); timerPeriodActive_ = false; }
}

void ImageRenderer::Resume() {
    if (running_.load() && frames_.size() > 1 && !timerPeriodActive_) {
        timerPeriodActive_ = timeBeginPeriod(1) == TIMERR_NOERROR;
    }
    paused_.store(false);
    if (wakeEvent_) SetEvent(wakeEvent_);
}

void ImageRenderer::SetVolume(float) {}

void ImageRenderer::SetMuted(bool) {}

void ImageRenderer::SetScaleMode(ScaleMode mode) {
    scaleMode_.store(mode);
    if (wakeEvent_) SetEvent(wakeEvent_);
}

void ImageRenderer::Resize(int width, int height) {
    width = std::max(1, width);
    height = std::max(1, height);
    {
        std::lock_guard<std::mutex> lock(renderMutex_);
        width_ = width;
        height_ = height;
        if (renderTarget_) {
            renderTarget_->Resize(D2D1::SizeU(static_cast<UINT32>(width), static_cast<UINT32>(height)));
        }
    }
    if (wakeEvent_) SetEvent(wakeEvent_);
}

} // namespace wcc
