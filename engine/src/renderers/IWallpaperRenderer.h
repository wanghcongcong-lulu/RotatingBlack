#pragma once

#include "core/Types.h"
#include <windows.h>
#include <string>

namespace wcc {

struct RendererConfig {
    float volume = 0.5f; // 0.0 - 1.0
    bool muted = false;
    ScaleMode scaleMode = ScaleMode::Fill;
    int width = 1920;
    int height = 1080;
    int refreshRate = 60;
    int fpsLimit = 60;
};

class IWallpaperRenderer {
public:
    virtual ~IWallpaperRenderer() = default;

    virtual bool Start(HWND hostHwnd, const WallpaperItem& item, const RendererConfig& config) = 0;
    virtual void Stop() = 0;
    virtual void Pause() = 0;
    virtual void Resume() = 0;
    virtual void SetVolume(float volume01) = 0;
    virtual void SetMuted(bool muted) = 0;
    virtual void SetScaleMode(ScaleMode mode) = 0;
    virtual void Resize(int width, int height) = 0;

    virtual bool IsReady() const { return IsRunning(); }
    virtual void SetFpsLimit(int) {}
    virtual bool IsRunning() const = 0;
    virtual bool IsPaused() const = 0;
    virtual std::string TypeName() const = 0;
};

} // namespace wcc
