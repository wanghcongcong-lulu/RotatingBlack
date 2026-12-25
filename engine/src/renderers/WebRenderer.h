#pragma once

#include "renderers/IWallpaperRenderer.h"

#include <objbase.h>
#include <WebView2.h>
#include <wrl/client.h>

#include <atomic>
#include <memory>
#include <string>

namespace wcc {

class WebRenderer : public IWallpaperRenderer {
public:
    WebRenderer();
    ~WebRenderer() override;

    bool Start(HWND hostHwnd, const WallpaperItem& item, const RendererConfig& config) override;
    void Stop() override;
    void Pause() override;
    void Resume() override;
    void SetVolume(float volume01) override;
    void SetMuted(bool muted) override;
    void SetScaleMode(ScaleMode mode) override;
    void Resize(int width, int height) override;

    bool IsReady() const override { return ready_; }
    void SetFpsLimit(int fps) override;
    void SendInput(const json& data);
    bool IsRunning() const override { return running_.load(); }
    bool IsPaused() const override { return paused_.load(); }
    std::string TypeName() const override { return "web"; }

    static void ReleaseSharedEnvironment();

private:
    struct SharedState {
        std::atomic<bool> alive{true};
    };

    void OnEnvironmentReady(ICoreWebView2Environment* env);
    void OnControllerCreated(ICoreWebView2Controller* controller);
    void ApplyPauseStateToPage();
    void ApplyAudioStateToPage();

    bool studio_ = false;
    bool ready_ = false;
    int fps_ = 60;
    std::wstring domain_;
    HWND hostHwnd_ = nullptr;
    std::wstring folderPath_;
    std::wstring entryFile_;
    int width_ = 1920;
    int height_ = 1080;
    float volume_ = 0.5f;
    bool muted_ = false;
    std::atomic<bool> running_{false};
    std::atomic<bool> paused_{false};

    std::shared_ptr<SharedState> lifetime_;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller_;
    Microsoft::WRL::ComPtr<ICoreWebView2> webview_;
};

} // namespace wcc
