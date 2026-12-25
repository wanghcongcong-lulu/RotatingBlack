#pragma once

#include "renderers/IWallpaperRenderer.h"

#include <d2d1.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace wcc {

class ImageRenderer : public IWallpaperRenderer {
public:
    ImageRenderer();
    ~ImageRenderer() override;

    bool Start(HWND hostHwnd, const WallpaperItem& item, const RendererConfig& config) override;
    void Stop() override;
    void Pause() override;
    void Resume() override;
    void SetVolume(float volume01) override;
    void SetMuted(bool muted) override;
    void SetScaleMode(ScaleMode mode) override;
    void Resize(int width, int height) override;

    bool IsReady() const override { return ready_.load(); }
    bool IsRunning() const override { return running_.load(); }
    bool IsPaused() const override { return paused_.load(); }
    std::string TypeName() const override { return "image"; }

private:
    struct DecodedFrame {
        std::vector<uint8_t> bgra; // full canvasSize (canvasWidth * canvasHeight * 4)
        UINT delayMs = 100;
    };

    bool LoadImageFrames(const std::wstring& filePath);
    bool EnsureRenderTargetLocked();
    void DrawFrameLocked(size_t frameIdx);
    void AnimLoop();

    HWND hostHwnd_ = nullptr;
    int width_ = 1920;
    int height_ = 1080;
    UINT canvasWidth_ = 0;
    UINT canvasHeight_ = 0;

    std::vector<DecodedFrame> frames_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap_;
    std::atomic<bool> ready_{false};
    size_t currentFrame_ = 0;

    std::atomic<bool> running_{false};
    std::atomic<bool> paused_{false};
    std::atomic<ScaleMode> scaleMode_{ScaleMode::Fill};

    std::mutex renderMutex_;
    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> renderTarget_;

    HANDLE wakeEvent_ = nullptr;
    std::thread animThread_;
    bool timerPeriodActive_ = false;
};

} // namespace wcc
