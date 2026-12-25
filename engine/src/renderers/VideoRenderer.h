#pragma once

#include "renderers/IWallpaperRenderer.h"

#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfmediaengine.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>

namespace wcc {

class VideoRenderer : public IWallpaperRenderer {
public:
    VideoRenderer();
    ~VideoRenderer() override;

    bool Start(HWND hostHwnd, const WallpaperItem& item, const RendererConfig& config) override;
    void Stop() override;
    void Pause() override;
    void Resume() override;
    void SetVolume(float volume01) override;
    void SetMuted(bool muted) override;
    void SetScaleMode(ScaleMode mode) override;
    void Resize(int width, int height) override;

    bool IsReady() const override { return framesPresented_ > 0; }
    void SetFpsLimit(int fps) override;
    bool IsRunning() const override { return running_.load(); }
    bool IsPaused() const override { return paused_.load(); }
    std::string TypeName() const override { return "video"; }

    // Called from IMFMediaEngineNotify callback on MF worker thread (lock-free PostMessage only)
    void PostMediaEventFromWorker(DWORD event, DWORD_PTR param1, DWORD param2);

private:
    static void EnsureTimerClassRegistered();
    static LRESULT CALLBACK TimerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleTimerMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    bool CreateTimerWindow();
    void DestroyTimerWindow();
    bool InitD3D11(HWND hwnd, int width, int height);
    bool InitMediaEngine(const std::wstring& filePath, float volume, bool muted);
    void HandleMediaEventOnUiThread(DWORD event, DWORD_PTR param1, DWORD_PTR param2);
    void RenderTickOnUiThread();

    HWND hostHwnd_ = nullptr;
    HWND timerHwnd_ = nullptr;
    int width_ = 1920;
    int height_ = 1080;
    DWORD videoWidth_ = 0;
    DWORD videoHeight_ = 0;
    uint64_t framesPresented_ = 0;

    std::atomic<bool> running_{false};
    std::atomic<bool> paused_{false};
    bool timerActive_ = false;
    bool timerPeriodActive_ = false;
    bool usingDirectComposition_ = false;
    UINT frameIntervalMs_ = 16;
    int refreshRate_ = 60;
    ScaleMode scaleMode_ = ScaleMode::Fill;
    float volume_ = 0.5f;
    bool muted_ = false;

    Microsoft::WRL::ComPtr<ID3D11Device> d3dDevice_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> d3dContext_;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain_;
    Microsoft::WRL::ComPtr<IDCompositionDevice> dcompDevice_;
    Microsoft::WRL::ComPtr<IDCompositionTarget> dcompTarget_;
    Microsoft::WRL::ComPtr<IDCompositionVisual> dcompVisual_;
    Microsoft::WRL::ComPtr<IMFDXGIDeviceManager> dxgiManager_;
    Microsoft::WRL::ComPtr<IMFMediaEngine> mediaEngine_;
    Microsoft::WRL::ComPtr<IMFMediaEngineNotify> mediaNotify_;
    UINT resetToken_ = 0;
};

} // namespace wcc
