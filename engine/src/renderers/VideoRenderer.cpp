#include "renderers/VideoRenderer.h"
#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <oleauto.h>
#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <mutex>

namespace wcc {

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kVideoTimerClass[] = L"WallpaperCC_VideoTimerWnd";
constexpr UINT WM_WCC_MEDIA_EVENT = WM_APP + 40;
constexpr UINT_PTR kVideoFrameTimerId = 2001;
bool g_videoTimerClassRegistered = false;

class MediaEngineNotify : public IMFMediaEngineNotify {
public:
    explicit MediaEngineNotify(VideoRenderer* owner) : owner_(owner) {}

    void Detach() {
        std::lock_guard<std::mutex> lock(mutex_);
        owner_ = nullptr;
    }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFMediaEngineNotify)) {
            *ppv = static_cast<IMFMediaEngineNotify*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return ++refCount_;
    }

    STDMETHODIMP_(ULONG) Release() override {
        ULONG r = --refCount_;
        if (r == 0) delete this;
        return r;
    }

    STDMETHODIMP EventNotify(DWORD event, DWORD_PTR param1, DWORD param2) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (owner_) {
            owner_->PostMediaEventFromWorker(event, param1, param2);
        }
        return S_OK;
    }

private:
    std::atomic<ULONG> refCount_{1};
    std::mutex mutex_;
    VideoRenderer* owner_;
};

} // namespace

VideoRenderer::VideoRenderer() = default;

VideoRenderer::~VideoRenderer() {
    Stop();
}

void VideoRenderer::EnsureTimerClassRegistered() {
    if (g_videoTimerClassRegistered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = TimerWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kVideoTimerClass;
    RegisterClassExW(&wc);
    g_videoTimerClassRegistered = true;
}

bool VideoRenderer::CreateTimerWindow() {
    EnsureTimerClassRegistered();
    timerHwnd_ = CreateWindowExW(
        0,
        kVideoTimerClass,
        L"",
        0,
        0, 0, 0, 0,
        HWND_MESSAGE,
        nullptr,
        GetModuleHandleW(nullptr),
        this
    );
    return timerHwnd_ != nullptr;
}

void VideoRenderer::DestroyTimerWindow() {
    if (timerHwnd_) {
        if (timerActive_) {
            KillTimer(timerHwnd_, kVideoFrameTimerId);
            timerActive_ = false;
        }
        if (IsWindow(timerHwnd_)) {
            DestroyWindow(timerHwnd_);
        }
        timerHwnd_ = nullptr;
    }
}

LRESULT CALLBACK VideoRenderer::TimerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    VideoRenderer* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<VideoRenderer*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->timerHwnd_ = hwnd;
    } else {
        self = reinterpret_cast<VideoRenderer*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleTimerMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT VideoRenderer::HandleTimerMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_WCC_MEDIA_EVENT) {
        HandleMediaEventOnUiThread(static_cast<DWORD>(wParam), static_cast<DWORD_PTR>(lParam), 0);
        return 0;
    }
    if (msg == WM_TIMER && wParam == kVideoFrameTimerId) {
        if (running_.load() && !paused_.load()) {
            RenderTickOnUiThread();
        }
        return 0;
    }
    return DefWindowProcW(timerHwnd_, msg, wParam, lParam);
}

void VideoRenderer::PostMediaEventFromWorker(DWORD event, DWORD_PTR param1, DWORD param2) {
    (void)param2;
    HWND target = timerHwnd_;
    if (target) {
        PostMessageW(target, WM_WCC_MEDIA_EVENT, static_cast<WPARAM>(event), static_cast<LPARAM>(param1));
    }
}

bool VideoRenderer::InitD3D11(HWND hwnd, int width, int height) {
    width = std::max(1, width);
    height = std::max(1, height);
    usingDirectComposition_ = false;

    D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };
    D3D_FEATURE_LEVEL createdLevel{};

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    HRESULT hr = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
        featureLevels, static_cast<UINT>(std::size(featureLevels)),
        D3D11_SDK_VERSION, &d3dDevice_, &createdLevel, &d3dContext_
    );

    if (FAILED(hr)) {
        flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        hr = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
            featureLevels, static_cast<UINT>(std::size(featureLevels)),
            D3D11_SDK_VERSION, &d3dDevice_, &createdLevel, &d3dContext_
        );
    }

    if (FAILED(hr)) {
        hr = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            featureLevels, static_cast<UINT>(std::size(featureLevels)),
            D3D11_SDK_VERSION, &d3dDevice_, &createdLevel, &d3dContext_
        );
    }

    if (FAILED(hr)) {
        Logger::Error("VideoRenderer: D3D11CreateDevice failed, hr=" + std::to_string(hr));
        return false;
    }

    ComPtr<ID3D10Multithread> multithread;
    if (SUCCEEDED(d3dDevice_.As(&multithread)) && multithread) {
        multithread->SetMultithreadProtected(TRUE);
    }

    hr = MFCreateDXGIDeviceManager(&resetToken_, &dxgiManager_);
    if (FAILED(hr)) {
        Logger::Error("VideoRenderer: MFCreateDXGIDeviceManager failed, hr=" + std::to_string(hr));
        return false;
    }
    hr = dxgiManager_->ResetDevice(d3dDevice_.Get(), resetToken_);
    if (FAILED(hr)) {
        Logger::Error("VideoRenderer: DXGI ResetDevice failed, hr=" + std::to_string(hr));
        return false;
    }

    ComPtr<IDXGIDevice1> dxgiDevice;
    hr = d3dDevice_.As(&dxgiDevice);
    if (FAILED(hr)) return false;

    ComPtr<IDXGIAdapter> adapter;
    hr = dxgiDevice->GetAdapter(&adapter);
    if (FAILED(hr)) return false;

    ComPtr<IDXGIFactory2> factory;
    hr = adapter->GetParent(IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return false;

    // PRIMARY PATH (CRITICAL for Win11 24H2/26H2 WS_EX_LAYERED Progman child windows!):
    // DirectComposition + CreateSwapChainForComposition renders visibly inside layered windows,
    // whereas CreateSwapChainForHwnd(FLIP_DISCARD) is silently invisible on WS_EX_LAYERED windows!
    DXGI_SWAP_CHAIN_DESC1 compDesc{};
    compDesc.Width = static_cast<UINT>(width);
    compDesc.Height = static_cast<UINT>(height);
    compDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    compDesc.Stereo = FALSE;
    compDesc.SampleDesc.Count = 1;
    compDesc.SampleDesc.Quality = 0;
    compDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    compDesc.BufferCount = 2;
    compDesc.Scaling = DXGI_SCALING_STRETCH;
    compDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    compDesc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

    hr = factory->CreateSwapChainForComposition(d3dDevice_.Get(), &compDesc, nullptr, &swapChain_);
    if (SUCCEEDED(hr) && swapChain_) {
        HRESULT dcompHr = DCompositionCreateDevice(dxgiDevice.Get(), IID_PPV_ARGS(&dcompDevice_));
        if (SUCCEEDED(dcompHr) && dcompDevice_) {
            dcompHr = dcompDevice_->CreateTargetForHwnd(hwnd, TRUE, &dcompTarget_);
        }
        if (SUCCEEDED(dcompHr) && dcompTarget_) {
            dcompHr = dcompDevice_->CreateVisual(&dcompVisual_);
        }
        if (SUCCEEDED(dcompHr) && dcompVisual_) {
            dcompHr = dcompVisual_->SetContent(swapChain_.Get());
        }
        if (SUCCEEDED(dcompHr)) {
            dcompHr = dcompTarget_->SetRoot(dcompVisual_.Get());
        }
        if (SUCCEEDED(dcompHr)) {
            dcompHr = dcompDevice_->Commit();
        }
        if (SUCCEEDED(dcompHr)) {
            usingDirectComposition_ = true;
            Logger::Info("VideoRenderer: Initialized DirectComposition swapchain (" +
                         std::to_string(width) + "x" + std::to_string(height) + ")");
            return true;
        }
        Logger::Warn("VideoRenderer: DirectComposition setup failed hr=" + std::to_string(dcompHr) + ", falling back to HWND swapchain");
        dcompVisual_.Reset();
        dcompTarget_.Reset();
        dcompDevice_.Reset();
        swapChain_.Reset();
    }

    // Fallback: traditional HWND swapchain (DXGI_SWAP_EFFECT_DISCARD works on layered windows if DComp unavailable)
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = static_cast<UINT>(width);
    desc.Height = static_cast<UINT>(height);
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Stereo = FALSE;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 1;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

    hr = factory->CreateSwapChainForHwnd(d3dDevice_.Get(), hwnd, &desc, nullptr, nullptr, &swapChain_);
    if (FAILED(hr)) {
        Logger::Error("VideoRenderer: CreateSwapChainForHwnd fallback failed, hr=" + std::to_string(hr));
        return false;
    }

    factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    return true;
}

bool VideoRenderer::InitMediaEngine(const std::wstring& filePath, float volume, bool muted) {
    ComPtr<IMFMediaEngineClassFactory> factory;
    HRESULT hr = CoCreateInstance(
        CLSID_MFMediaEngineClassFactory,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory)
    );
    if (FAILED(hr)) {
        Logger::Error("VideoRenderer: CoCreateInstance(MFMediaEngineClassFactory) failed, hr=" + std::to_string(hr));
        return false;
    }

    ComPtr<IMFAttributes> attrs;
    hr = MFCreateAttributes(&attrs, 4);
    if (FAILED(hr)) return false;

    auto* notify = new MediaEngineNotify(this);
    mediaNotify_.Attach(notify);

    attrs->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, mediaNotify_.Get());
    attrs->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, dxgiManager_.Get());
    attrs->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);

    hr = factory->CreateInstance(0, attrs.Get(), &mediaEngine_);
    if (FAILED(hr)) {
        Logger::Error("VideoRenderer: IMFMediaEngineClassFactory::CreateInstance failed, hr=" + std::to_string(hr));
        notify->Detach();
        mediaNotify_.Reset();
        return false;
    }

    mediaEngine_->SetLoop(TRUE);
    mediaEngine_->SetAutoPlay(TRUE);
    mediaEngine_->SetVolume(std::clamp(volume, 0.0f, 1.0f));
    mediaEngine_->SetMuted(muted ? TRUE : FALSE);

    std::wstring url = PathToFileUrl(std::filesystem::path(filePath));
    BSTR bstrUrl = SysAllocString(url.c_str());
    hr = mediaEngine_->SetSource(bstrUrl);
    SysFreeString(bstrUrl);

    if (FAILED(hr)) {
        Logger::Error("VideoRenderer: SetSource failed for " + WideToUtf8(filePath) + ", hr=" + std::to_string(hr));
        return false;
    }

    return SUCCEEDED(mediaEngine_->Load());
}

bool VideoRenderer::Start(HWND hostHwnd, const WallpaperItem& item, const RendererConfig& config) {
    Stop();

    std::filesystem::path videoPath = Utf8ToWide(item.localPath);
    std::error_code ec;
    if (!std::filesystem::exists(videoPath, ec)) {
        Logger::Error("VideoRenderer: File does not exist: " + item.localPath);
        return false;
    }

    hostHwnd_ = hostHwnd;
    width_ = std::max(1, config.width);
    height_ = std::max(1, config.height);
    volume_ = config.volume;
    muted_ = config.muted;
    scaleMode_ = config.scaleMode;
    refreshRate_ = std::clamp(config.refreshRate > 0 ? config.refreshRate : 60, 30, 240);
    SetFpsLimit(config.fpsLimit);
    paused_.store(false);
    videoWidth_ = 0;
    videoHeight_ = 0;
    framesPresented_ = 0;

    if (!CreateTimerWindow()) {
        Logger::Error("VideoRenderer: CreateTimerWindow failed.");
        Stop();
        return false;
    }

    if (!InitD3D11(hostHwnd, width_, height_)) {
        Stop();
        return false;
    }

    running_.store(true);

    if (!InitMediaEngine(videoPath.wstring(), volume_, muted_)) {
        Stop();
        return false;
    }

    if (!timerPeriodActive_) {
        timerPeriodActive_ = timeBeginPeriod(1) == TIMERR_NOERROR;
    }
    timerActive_ = SetTimer(timerHwnd_, kVideoFrameTimerId, frameIntervalMs_, nullptr) != 0;
    if (!timerActive_) { Stop(); return false; }

    Logger::Info("VideoRenderer started: " + item.localPath + " (dcomp=" +
                 (usingDirectComposition_ ? "true" : "false") + ", pacing=" +
                 std::to_string(refreshRate_) + "Hz / " + std::to_string(frameIntervalMs_) + "ms)");
    return true;
}

void VideoRenderer::HandleMediaEventOnUiThread(DWORD event, DWORD_PTR param1, DWORD_PTR param2) {
    (void)param2;
    if (!running_.load() || !mediaEngine_) return;

    switch (event) {
        case MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA: {
            DWORD vw = 0, vh = 0;
            if (SUCCEEDED(mediaEngine_->GetNativeVideoSize(&vw, &vh))) {
                videoWidth_ = vw;
                videoHeight_ = vh;
                Logger::Info("VideoRenderer metadata loaded: " + std::to_string(vw) + "x" + std::to_string(vh));
            }
            break;
        }
        case MF_MEDIA_ENGINE_EVENT_CANPLAY: {
            if (!paused_.load()) {
                mediaEngine_->Play();
            }
            break;
        }
        case MF_MEDIA_ENGINE_EVENT_ERROR: {
            running_.store(false);
            Logger::Error("VideoRenderer: MediaEngine error event received (param1=" +
                          std::to_string(param1) + ")");
            break;
        }
        default:
            break;
    }
}

void VideoRenderer::RenderTickOnUiThread() {
    if (!mediaEngine_ || !swapChain_ || !d3dContext_) return;

    LONGLONG pts = 0;
    if (mediaEngine_->OnVideoStreamTick(&pts) != S_OK) {
        return;
    }

    ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT hr = swapChain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr) || !backBuffer) return;

    RECT dstRect{ 0, 0, width_, height_ };
    MFVideoNormalizedRect srcRect{ 0.0f, 0.0f, 1.0f, 1.0f };
    MFARGB borderColor{ 0, 0, 0, 255 };

    // Always clear backbuffer to opaque black when using premultiplied alpha or fit mode
    if (usingDirectComposition_ || scaleMode_ == ScaleMode::Fit) {
        ComPtr<ID3D11RenderTargetView> rtv;
        if (SUCCEEDED(d3dDevice_->CreateRenderTargetView(backBuffer.Get(), nullptr, &rtv))) {
            const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
            d3dContext_->ClearRenderTargetView(rtv.Get(), clearColor);
        }
    }

    if (videoWidth_ > 0 && videoHeight_ > 0 && width_ > 0 && height_ > 0) {
        double videoAspect = static_cast<double>(videoWidth_) / static_cast<double>(videoHeight_);
        double targetAspect = static_cast<double>(width_) / static_cast<double>(height_);

        if (scaleMode_ == ScaleMode::Fill) {
            if (videoAspect > targetAspect) {
                float frac = static_cast<float>(targetAspect / videoAspect);
                float margin = (1.0f - frac) * 0.5f;
                srcRect.left = margin;
                srcRect.right = 1.0f - margin;
            } else if (videoAspect < targetAspect) {
                float frac = static_cast<float>(videoAspect / targetAspect);
                float margin = (1.0f - frac) * 0.5f;
                srcRect.top = margin;
                srcRect.bottom = 1.0f - margin;
            }
        } else if (scaleMode_ == ScaleMode::Fit) {
            if (videoAspect > targetAspect) {
                int fitH = static_cast<int>(std::round(width_ / videoAspect));
                int top = (height_ - fitH) / 2;
                dstRect = { 0, top, width_, top + fitH };
            } else {
                int fitW = static_cast<int>(std::round(height_ * videoAspect));
                int left = (width_ - fitW) / 2;
                dstRect = { left, 0, left + fitW, height_ };
            }
        }
    }

    hr = mediaEngine_->TransferVideoFrame(backBuffer.Get(), &srcRect, &dstRect, &borderColor);
    if (SUCCEEDED(hr)) {
        if (SUCCEEDED(swapChain_->Present(0, 0))) ++framesPresented_;
        else running_.store(false);
    }
}

void VideoRenderer::Stop() {
    bool wasRunning = running_.exchange(false);
    paused_.store(false);

    if (mediaNotify_) {
        static_cast<MediaEngineNotify*>(mediaNotify_.Get())->Detach();
    }

    DestroyTimerWindow();
    if (timerPeriodActive_) {
        timeEndPeriod(1);
        timerPeriodActive_ = false;
    }

    if (mediaEngine_) {
        mediaEngine_->Pause();
        mediaEngine_->Shutdown();
        mediaEngine_.Reset();
    }
    mediaNotify_.Reset();

    if (dcompTarget_ && dcompDevice_) {
        dcompTarget_->SetRoot(nullptr);
        dcompDevice_->Commit();
    }
    dcompVisual_.Reset();
    dcompTarget_.Reset();
    dcompDevice_.Reset();
    usingDirectComposition_ = false;

    swapChain_.Reset();
    dxgiManager_.Reset();
    d3dContext_.Reset();
    d3dDevice_.Reset();

    if (wasRunning && framesPresented_ > 0) {
        Logger::Info("VideoRenderer stopped cleanly (frames presented: " + std::to_string(framesPresented_) + ").");
    }
    framesPresented_ = 0;
    hostHwnd_ = nullptr;
}

void VideoRenderer::Pause() {
    paused_.store(true);
    if (timerPeriodActive_) { timeEndPeriod(1); timerPeriodActive_ = false; }
    if (timerHwnd_ && timerActive_) {
        KillTimer(timerHwnd_, kVideoFrameTimerId);
        timerActive_ = false;
    }
    if (mediaEngine_) {
        mediaEngine_->Pause();
    }
}

void VideoRenderer::Resume() {
    paused_.store(false);
    if (running_.load() && timerHwnd_ && !timerActive_) {
        if (!timerPeriodActive_) timerPeriodActive_ = timeBeginPeriod(1) == TIMERR_NOERROR;
        timerActive_ = SetTimer(timerHwnd_, kVideoFrameTimerId, frameIntervalMs_, nullptr) != 0;
        if (!timerActive_) { running_.store(false); return; }
    }
    if (mediaEngine_) {
        mediaEngine_->Play();
    }
}

void VideoRenderer::SetFpsLimit(int fps) {
    int effective = std::min(refreshRate_, std::clamp(fps, 15, 120));
    frameIntervalMs_ = static_cast<UINT>(std::lround(1000.0 / effective));
    if (timerActive_) SetTimer(timerHwnd_, kVideoFrameTimerId, frameIntervalMs_, nullptr);
}

void VideoRenderer::SetVolume(float volume01) {
    volume_ = std::clamp(volume01, 0.0f, 1.0f);
    if (mediaEngine_) {
        mediaEngine_->SetVolume(volume_);
    }
}

void VideoRenderer::SetMuted(bool muted) {
    muted_ = muted;
    if (mediaEngine_) {
        mediaEngine_->SetMuted(muted ? TRUE : FALSE);
    }
}

void VideoRenderer::SetScaleMode(ScaleMode mode) {
    scaleMode_ = mode;
}

void VideoRenderer::Resize(int width, int height) {
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    if (swapChain_ && d3dContext_) {
        d3dContext_->OMSetRenderTargets(0, nullptr, nullptr);
        d3dContext_->Flush();
        swapChain_->ResizeBuffers(0, static_cast<UINT>(width_), static_cast<UINT>(height_), DXGI_FORMAT_UNKNOWN, 0);
        if (dcompDevice_) {
            dcompDevice_->Commit();
        }
    }
}

} // namespace wcc
