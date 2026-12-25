#include "renderers/WebRenderer.h"
#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <WebView2EnvironmentOptions.h>
#include <wrl.h>
#include <filesystem>
#include <functional>
#include <string_view>
#include <sstream>
#include <algorithm>

namespace wcc {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;

namespace {
ComPtr<ICoreWebView2Environment> g_wallpaperWebViewEnv;

constexpr wchar_t kPauseHookScript[] = LR"JS(
(() => {
  if (window.__wccHooked) return;
  window.__wccHooked = true;
  const raf = requestAnimationFrame.bind(window);
  const cancel = cancelAnimationFrame.bind(window);
  const queue = new Map();
  const playing = new Set();
  const animations = new Set();
  let paused = false, nextId = 0, scheduled = 0, deadline = 0, fps = 60;
  function schedule() {
    if (!paused && !scheduled && queue.size) scheduled = raf(flush);
  }
  function flush(now) {
    scheduled = 0;
    if (now >= deadline - 0.5) {
      const interval = 1000 / fps;
      deadline = Math.abs(deadline - now) < interval ? deadline + interval : now + interval;
      for (const id of Array.from(queue.keys())) {
        if (paused) break;
        const cb = queue.get(id);
        queue.delete(id);
        if (cb) {
          try { cb(now); } catch (error) { console.error(error); }
        }
      }
    }
    schedule();
  }
  window.requestAnimationFrame = cb => {
    queue.set(++nextId, cb);
    schedule();
    return nextId;
  };
  window.cancelAnimationFrame = id => queue.delete(id);
  window.__wccSetFPS = value => {fps = value; deadline = 0;};
  window.__wccSetPaused = value => {
    if (paused === value) return;
    paused = value;
    if (paused) {
      cancel(scheduled);
      scheduled = 0;
      try { window.__wallpaperPause?.(); } catch (error) { console.error(error); }
      for (const element of document.querySelectorAll('video,audio')) {
        if (!element.paused) { playing.add(element); element.pause(); }
      }
      for (const animation of document.getAnimations()) {
        if (animation.playState === 'running') { animations.add(animation); animation.pause(); }
      }
    } else {
      deadline = 0;
      try { window.__wallpaperResume?.(); } catch (error) { console.error(error); }
      for (const element of playing) if (element.isConnected) element.play().catch(()=>{});
      for (const animation of animations) if (animation.playState === 'paused') animation.play();
      playing.clear();
      animations.clear();
      schedule();
    }
  };
  window.__wccSetVolume = (vol,muted) => {
    document.querySelectorAll('video,audio').forEach(element => {
      element.volume = vol;
      element.muted = muted;
    });
  };
  window.chrome?.webview?.addEventListener('message', event => {
    const data = event.data;
    if (data.type === 'pointer') {
      const init = {clientX:data.x*innerWidth,clientY:data.y*innerHeight,bubbles:true};
      window.dispatchEvent(new PointerEvent('pointermove',init));
      if (data.click) window.dispatchEvent(new MouseEvent('click',init));
    }
  });
})();
)JS";
} // namespace

WebRenderer::WebRenderer() : lifetime_(std::make_shared<SharedState>()) {}

WebRenderer::~WebRenderer() {
    Stop();
}

void WebRenderer::ReleaseSharedEnvironment() {
    g_wallpaperWebViewEnv.Reset();
}

bool WebRenderer::Start(HWND hostHwnd, const WallpaperItem& item, const RendererConfig& config) {
    Stop();

    std::filesystem::path targetPath = Utf8ToWide(item.localPath);
    std::error_code ec;
    if (!std::filesystem::exists(targetPath, ec)) {
        Logger::Error("WebRenderer: path does not exist: " + item.localPath);
        return false;
    }

    if (std::filesystem::is_directory(targetPath, ec)) {
        folderPath_ = targetPath.wstring();
        entryFile_ = Utf8ToWide(item.entryFile.empty() ? "index.html" : item.entryFile);
    } else {
        folderPath_ = targetPath.parent_path().wstring();
        entryFile_ = targetPath.filename().wstring();
    }

    studio_ = item.studio;
    ready_ = false;
    fps_ = config.fpsLimit;
    if (!std::filesystem::is_regular_file(std::filesystem::path(folderPath_) / entryFile_, ec)) {
        Logger::Error("WebRenderer: missing entry file");
        return false;
    }
    const auto originId = std::hash<std::wstring>{}(folderPath_);
    domain_ = L"wall-" + std::to_wstring(originId) + L".wallpaper.local";
    hostHwnd_ = hostHwnd;
    width_ = std::max(1, config.width);
    height_ = std::max(1, config.height);
    volume_ = config.volume;
    muted_ = config.muted;
    paused_.store(false);
    lifetime_ = std::make_shared<SharedState>();
    running_.store(true);

    if (g_wallpaperWebViewEnv) {
        OnEnvironmentReady(g_wallpaperWebViewEnv.Get());
        return true;
    }

    auto userDataDir = (GetAppDataDir() / L"WebView2Data" / L"WallpaperEnv").wstring();
    auto options = Make<CoreWebView2EnvironmentOptions>();
    options->put_AdditionalBrowserArguments(
        L"--autoplay-policy=no-user-gesture-required --disable-features=CalculateNativeWinOcclusion "
        L"--enable-gpu-rasterization --enable-zero-copy "
        L"--enable-features=CanvasOopRasterization"
    );

    auto weakLife = std::weak_ptr<SharedState>(lifetime_);
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr,
        userDataDir.c_str(),
        options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this, weakLife](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                auto life = weakLife.lock();
                if (!life || !life->alive.load()) return S_OK;
                if (FAILED(result) || !env) {
                    Logger::Error("WebRenderer: CreateCoreWebView2Environment failed, hr=" + std::to_string(result));
                    running_.store(false);
                    return S_OK;
                }
                g_wallpaperWebViewEnv = env;
                OnEnvironmentReady(env);
                return S_OK;
            }
        ).Get()
    );

    if (FAILED(hr)) {
        Logger::Error("WebRenderer: CreateCoreWebView2EnvironmentWithOptions immediate failure, hr=" + std::to_string(hr));
        running_.store(false);
        return false;
    }

    Logger::Info("WebRenderer starting for folder: " + WideToUtf8(folderPath_));
    return true;
}

void WebRenderer::OnEnvironmentReady(ICoreWebView2Environment* env) {
    if (!env || !hostHwnd_ || !IsWindow(hostHwnd_)) return;

    auto weakLife = std::weak_ptr<SharedState>(lifetime_);
    HRESULT hr = env->CreateCoreWebView2Controller(
        hostHwnd_,
        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [this, weakLife](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
                auto life = weakLife.lock();
                if (!life || !life->alive.load()) {
                    if (controller) controller->Close();
                    return S_OK;
                }
                if (FAILED(result) || !controller) {
                    Logger::Error("WebRenderer: CreateCoreWebView2Controller failed, hr=" + std::to_string(result));
                    running_.store(false);
                    return S_OK;
                }
                OnControllerCreated(controller);
                return S_OK;
            }
        ).Get()
    );
    if (FAILED(hr)) running_.store(false);
}

void WebRenderer::OnControllerCreated(ICoreWebView2Controller* controller) {
    controller_ = controller;
    controller_->get_CoreWebView2(&webview_);
    if (!webview_) { running_.store(false); return; }

    // Pure OLED black background to avoid white flash during load
    ComPtr<ICoreWebView2Controller2> ctrl2;
    if (SUCCEEDED(controller_.As(&ctrl2)) && ctrl2) {
        COREWEBVIEW2_COLOR bg{ 255, 0, 0, 0 };
        ctrl2->put_DefaultBackgroundColor(bg);
    }

    RECT bounds{ 0, 0, width_, height_ };
    controller_->put_Bounds(bounds);
    controller_->put_IsVisible(TRUE);

    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(webview_->get_Settings(&settings)) && settings) {
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_AreDevToolsEnabled(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_IsZoomControlEnabled(FALSE);
        settings->put_AreDefaultScriptDialogsEnabled(FALSE);
    }

    ComPtr<ICoreWebView2_3> webview3;
    if (FAILED(webview_.As(&webview3)) || FAILED(webview3->SetVirtualHostNameToFolderMapping(
            domain_.c_str(), folderPath_.c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY))) {
        running_.store(false);
        return;
    }
    auto weakLife = std::weak_ptr<SharedState>(lifetime_);
    EventRegistrationToken token{};
    // Keep the wallpaper at its own origin when forwarding desktop input.
    const auto origin = L"https://" + domain_ + L"/";
    webview_->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
        [origin](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
            LPWSTR raw = nullptr;
            if (FAILED(args->get_Uri(&raw)) || !raw || !std::wstring_view(raw).starts_with(origin)) {
                args->put_Cancel(TRUE);
            }
            CoTaskMemFree(raw);
            return S_OK;
        }).Get(), &token);
    webview_->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
        [this, weakLife](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
            auto life = weakLife.lock();
            if (!life || !life->alive.load()) return S_OK;
            BOOL ok = FALSE;
            args->get_IsSuccess(&ok);
            if (!ok) {
                running_.store(false);
                return S_OK;
            }
            ApplyAudioStateToPage();
            ApplyPauseStateToPage();
            SetFpsLimit(fps_);
            if (!studio_) ready_ = true;
            return S_OK;
        }).Get(), &token);
    webview_->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
        [this, weakLife](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
            auto life = weakLife.lock();
            if (!life || !life->alive.load()) return S_OK;
            COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
            args->get_ProcessFailedKind(&kind);
            if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED ||
                kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) running_.store(false);
            return S_OK;
        }).Get(), &token);
    if (studio_) {
        webview_->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this, weakLife](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                auto life = weakLife.lock();
                if (!life || !life->alive.load()) return S_OK;
                LPWSTR raw = nullptr;
                if (SUCCEEDED(args->get_WebMessageAsJson(&raw)) && raw) {
                    auto msg = json::parse(WideToUtf8(raw), nullptr, false);
                    CoTaskMemFree(raw);
                    if (msg.is_object() && msg["type"] == "sceneReady") ready_ = true;
                    if (msg.is_object() && msg["type"] == "sceneError") running_.store(false);
                }
                return S_OK;
            }).Get(), &token);
    }
    std::wstring entry = entryFile_;
    std::replace(entry.begin(), entry.end(), L'\\', L'/');
    std::wstring url = L"https://" + domain_ + L"/" + entry;
    ApplyAudioStateToPage();
    HRESULT hr = webview_->AddScriptToExecuteOnDocumentCreated(kPauseHookScript,
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            [this, weakLife, url](HRESULT result, LPCWSTR) -> HRESULT {
                auto life = weakLife.lock();
                if (!life || !life->alive.load()) return S_OK;
                if (FAILED(result) || FAILED(webview_->Navigate(url.c_str()))) running_.store(false);
                return S_OK;
            }).Get());
    if (FAILED(hr)) running_.store(false);
}

void WebRenderer::Stop() {
    if (lifetime_) {
        lifetime_->alive.store(false);
    }
    running_.store(false);
    paused_.store(false);

    if (controller_) {
        controller_->Close();
        controller_.Reset();
    }
    webview_.Reset();
    hostHwnd_ = nullptr;
}

void WebRenderer::Pause() {
    paused_.store(true);
    ApplyPauseStateToPage();
}

void WebRenderer::Resume() {
    paused_.store(false);
    ApplyPauseStateToPage();
}

void WebRenderer::ApplyPauseStateToPage() {
    if (!webview_) return;
    bool isPaused = paused_.load();

    // Mute while paused, restore mute state on resume
    ComPtr<ICoreWebView2_8> wv8;
    if (SUCCEEDED(webview_.As(&wv8)) && wv8) {
        wv8->put_IsMuted((isPaused || muted_) ? TRUE : FALSE);
    }

    std::wstring script = isPaused
        ? L"if(window.__wccSetPaused) window.__wccSetPaused(true);"
        : L"if(window.__wccSetPaused) window.__wccSetPaused(false);";
    webview_->ExecuteScript(script.c_str(), nullptr);
}

void WebRenderer::ApplyAudioStateToPage() {
    if (!webview_) return;
    ComPtr<ICoreWebView2_8> wv8;
    if (SUCCEEDED(webview_.As(&wv8)) && wv8) {
        wv8->put_IsMuted((paused_.load() || muted_) ? TRUE : FALSE);
    }
    std::wostringstream oss;
    oss << L"if(window.__wccSetVolume) window.__wccSetVolume(" << volume_
        << L", " << (muted_ ? L"true" : L"false") << L");";
    webview_->ExecuteScript(oss.str().c_str(), nullptr);
}

void WebRenderer::SendInput(const json& data) {
    if (ready_ && webview_ && !paused_.load()) {
        webview_->PostWebMessageAsJson(Utf8ToWide(data.dump()).c_str());
    }
}

void WebRenderer::SetFpsLimit(int fps) {
    fps_ = std::clamp(fps, 15, 120);
    if (!webview_) return;
    if (studio_) {
        webview_->PostWebMessageAsJson(Utf8ToWide(json{{"type", "fps"}, {"value", fps_}}.dump()).c_str());
    } else {
        auto script = L"window.__wccSetFPS?.(" + std::to_wstring(fps_) + L")";
        webview_->ExecuteScript(script.c_str(), nullptr);
    }
}

void WebRenderer::SetVolume(float volume01) {
    volume_ = std::clamp(volume01, 0.0f, 1.0f);
    ApplyAudioStateToPage();
}

void WebRenderer::SetMuted(bool muted) {
    muted_ = muted;
    ApplyAudioStateToPage();
}

void WebRenderer::SetScaleMode(ScaleMode mode) {
    (void)mode; // Web wallpapers fill their viewport natively
}

void WebRenderer::Resize(int width, int height) {
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    if (controller_) {
        RECT bounds{ 0, 0, width_, height_ };
        controller_->put_Bounds(bounds);
    }
}

} // namespace wcc
