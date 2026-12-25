#include "ui/MainWindow.h"
#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <WebView2EnvironmentOptions.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <windowsx.h>
#include <wrl.h>

#include <vector>

namespace wcc {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;

namespace {
constexpr wchar_t kMainWindowClass[] = L"WallpaperCC_MainControlWnd";
bool g_mainClassRegistered = false;

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_COLOR_NONE
#define DWMWA_COLOR_NONE 0xFFFFFFFE
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif
constexpr DWORD kDwmBackdropNone = 1;    // DWMSBT_NONE (pure solid, zero grey haze or bleed-through)
} // namespace

MainWindow::MainWindow() = default;

MainWindow::~MainWindow() {
    Destroy();
}

void MainWindow::EnsureClassRegistered() {
    if (g_mainClassRegistered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(101));
    wc.hIconSm = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(101));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = kMainWindowClass;
    RegisterClassExW(&wc);
    g_mainClassRegistered = true;
}

bool MainWindow::Create(const std::string& devUrl, MessageHandler onMessage, CloseHandler onCloseRequested) {
    EnsureClassRegistered();
    devUrl_ = devUrl;
    onMessage_ = std::move(onMessage);
    onCloseRequested_ = std::move(onCloseRequested);

    // Compute centered initial size scaled cleanly for primary monitor's REAL effective DPI (1240x780 logical DIPs)
    HMONITOR hMon = MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    UINT dpiX = 96, dpiY = 96;
    if (!hMon || FAILED(GetDpiForMonitor(hMon, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) || dpiX == 0) {
        dpiX = GetDpiForSystem();
        if (dpiX == 0) dpiX = 96;
    }
    UINT dpi = dpiX;

    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT workArea{};
    if (hMon && GetMonitorInfoW(hMon, &mi)) {
        workArea = mi.rcWork;
    } else if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0)) {
        workArea = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    }
    int workW = workArea.right - workArea.left;
    int workH = workArea.bottom - workArea.top;
    int margin = MulDiv(40, static_cast<int>(dpi), 96);

    int width = MulDiv(1240, static_cast<int>(dpi), 96);
    int height = MulDiv(780, static_cast<int>(dpi), 96);
    if (workW > margin) width = std::min(width, workW - margin);
    if (workH > margin) height = std::min(height, workH - margin);

    int x = workArea.left + std::max(0, (workW - width) / 2);
    int y = workArea.top + std::max(0, (workH - height) / 2);

    DWORD style = WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN;
    hwnd_ = CreateWindowExW(
        WS_EX_APPWINDOW,
        kMainWindowClass,
        L"Rotating Black",
        style,
        x, y, width, height,
        nullptr,
        nullptr,
        GetModuleHandleW(nullptr),
        this
    );

    if (!hwnd_) {
        Logger::Error("MainWindow: CreateWindowExW failed, err=" + std::to_string(GetLastError()));
        return false;
    }

    // Win11 rounded corners + no grey outer border + solid pure-black/pure-white backdrop (DWMSBT_NONE)
    DWORD cornerPref = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
    COLORREF borderNone = DWMWA_COLOR_NONE;
    HRESULT hrBorder = DwmSetWindowAttribute(hwnd_, DWMWA_BORDER_COLOR, &borderNone, sizeof(borderNone));
    MARGINS margins{ 0, 0, 0, 0 };
    DwmExtendFrameIntoClientArea(hwnd_, &margins);

    Logger::Info("MainWindow DWM border color set to NONE hr=" + std::to_string(hrBorder));
    ApplyThemeBackdrop("dark");

    return true;
}

void MainWindow::ApplyThemeBackdrop(const std::string& theme) {
    isLightTheme_ = (theme == "light");
    if (!hwnd_ || !IsWindow(hwnd_)) return;

    BOOL darkMode = isLightTheme_ ? FALSE : TRUE;
    DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));

    COLORREF borderNone = DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(hwnd_, DWMWA_BORDER_COLOR, &borderNone, sizeof(borderNone));

    // DWMSBT_NONE eliminates dark Acrylic grey haze and underlying-window vertical line bleed-through
    DWORD backdropType = kDwmBackdropNone;
    HRESULT hrBackdrop = DwmSetWindowAttribute(hwnd_, DWMWA_SYSTEMBACKDROP_TYPE, &backdropType, sizeof(backdropType));

    // Sync WebView2 default background color to pure solid #000000 (dark) or #FFFFFF (light)
    if (controller_) {
        ComPtr<ICoreWebView2Controller2> ctrl2;
        if (SUCCEEDED(controller_.As(&ctrl2)) && ctrl2) {
            COREWEBVIEW2_COLOR bg = isLightTheme_
                ? COREWEBVIEW2_COLOR{ 255, 255, 255, 255 }
                : COREWEBVIEW2_COLOR{ 255, 0, 0, 0 };
            ctrl2->put_DefaultBackgroundColor(bg);
        }
    }

    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_UPDATENOW);

    Logger::Info("MainWindow solid theme backdrop applied: theme=" + std::string(isLightTheme_ ? "light" : "dark") +
                 " backdrop=DWMSBT_NONE(1) hr=" + std::to_string(hrBackdrop));
}

void MainWindow::Destroy() {
    DestroyWebView();
    env_.Reset();
    if (hwnd_ && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

void MainWindow::ShowAndRestore() {
    if (!hwnd_) return;
    if (IsIconic(hwnd_)) {
        ShowWindow(hwnd_, SW_RESTORE);
    } else {
        ShowWindow(hwnd_, SW_SHOW);
    }
    SetForegroundWindow(hwnd_);
    UpdateWindow(hwnd_);

    if (!controller_ && !webviewInitializing_) {
        InitWebView();
    } else {
        ResizeWebView();
    }
}

void MainWindow::HideAndReclaimMemory() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, SW_HIDE);
    // Destroy the WebView2 UI controller to release browser/renderer RAM while minimized to tray!
    DestroyWebView();
    Logger::Info("MainWindow hidden to tray; UI WebView2 controller destroyed for memory reclamation.");
}

bool MainWindow::IsVisible() const {
    return hwnd_ && IsWindowVisible(hwnd_);
}

void MainWindow::PostJsonMessage(const std::string& jsonStr) {
    if (!webview_) return;
    std::wstring wjson = Utf8ToWide(jsonStr);
    webview_->PostWebMessageAsJson(wjson.c_str());
}

void MainWindow::HandleWindowAction(const std::string& action) {
    if (!hwnd_) return;
    if (action == "minimize") {
        ShowWindow(hwnd_, SW_MINIMIZE);
    } else if (action == "maximize") {
        ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
    } else if (action == "restore") {
        ShowWindow(hwnd_, SW_RESTORE);
    } else if (action == "close") {
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
    } else if (action == "drag") {
        ReleaseCapture();
        SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
    }
}

std::filesystem::path MainWindow::LocateUiDistDir() const {
    auto exeDir = GetExecutableDir();
    std::vector<std::filesystem::path> candidates = {
        exeDir / L"ui",
        exeDir / L"ui" / L"dist",
        exeDir.parent_path() / L"ui" / L"dist",
        exeDir.parent_path().parent_path() / L"ui" / L"dist",
        exeDir.parent_path().parent_path().parent_path() / L"ui" / L"dist"
    };
    std::error_code ec;
    for (const auto& dir : candidates) {
        if (std::filesystem::exists(dir / L"index.html", ec)) {
            return std::filesystem::weakly_canonical(dir, ec);
        }
    }
    return {};
}

void MainWindow::InitWebView() {
    if (!hwnd_ || webviewInitializing_) return;
    webviewInitializing_ = true;
    webviewLife_ = std::make_shared<SharedState>();

    if (env_) {
        OnEnvironmentReady(env_.Get());
        return;
    }

    auto userDataDir = (GetAppDataDir() / L"WebView2Data" / L"MainUiEnv").wstring();
    auto options = Make<CoreWebView2EnvironmentOptions>();
    options->put_AdditionalBrowserArguments(
        L"--autoplay-policy=no-user-gesture-required "
        L"--enable-gpu-rasterization --enable-zero-copy "
        L"--enable-webgl --use-angle=d3d11 --enable-features=CanvasOopRasterization"
    );

    auto weakLife = std::weak_ptr<SharedState>(webviewLife_);
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr,
        userDataDir.c_str(),
        options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this, weakLife](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                auto life = weakLife.lock();
                if (!life || !life->alive.load()) return S_OK;
                if (FAILED(result) || !env) {
                    Logger::Error("MainWindow: CreateCoreWebView2Environment failed, hr=" + std::to_string(result));
                    NotifyUiFailure();
                    return S_OK;
                }
                env_ = env;
                OnEnvironmentReady(env);
                return S_OK;
            }
        ).Get()
    );

    if (FAILED(hr)) {
        Logger::Error("MainWindow: CreateCoreWebView2EnvironmentWithOptions failed, hr=" + std::to_string(hr));
        NotifyUiFailure();
    }
}

void MainWindow::OnEnvironmentReady(ICoreWebView2Environment* env) {
    if (!env || !hwnd_ || !IsWindow(hwnd_)) {
        webviewInitializing_ = false;
        return;
    }

    auto weakLife = std::weak_ptr<SharedState>(webviewLife_);
    const HRESULT hr = env->CreateCoreWebView2Controller(
        hwnd_,
        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [this, weakLife](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
                auto life = weakLife.lock();
                if (!life || !life->alive.load()) {
                    if (controller) controller->Close();
                    return S_OK;
                }
                webviewInitializing_ = false;
                if (FAILED(result) || !controller) {
                    Logger::Error("MainWindow: CreateCoreWebView2Controller failed, hr=" + std::to_string(result));
                    NotifyUiFailure();
                    return S_OK;
                }
                OnControllerCreated(controller);
                return S_OK;
            }
        ).Get()
    );
    if (FAILED(hr)) NotifyUiFailure();
}

void MainWindow::NotifyUiFailure() {
    webviewInitializing_ = false;
    if (hwnd_) PostMessageW(hwnd_, WM_APP + 42, 0, 0);
}

void MainWindow::OnControllerCreated(ICoreWebView2Controller* controller) {
    controller_ = controller;
    controller_->get_CoreWebView2(&webview_);
    if (!webview_) { NotifyUiFailure(); return; }

    ComPtr<ICoreWebView2Controller2> ctrl2;
    if (SUCCEEDED(controller_.As(&ctrl2)) && ctrl2) {
        // Pure solid #000000 (dark) or #FFFFFF (light) matching current theme
        COREWEBVIEW2_COLOR bg = isLightTheme_
            ? COREWEBVIEW2_COLOR{ 255, 255, 255, 255 }
            : COREWEBVIEW2_COLOR{ 255, 0, 0, 0 };
        ctrl2->put_DefaultBackgroundColor(bg);
    }

    ResizeWebView();
    controller_->put_IsVisible(!IsIconic(hwnd_) && IsWindowVisible(hwnd_));

    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(webview_->get_Settings(&settings)) && settings) {
        settings->put_IsWebMessageEnabled(TRUE);
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_IsZoomControlEnabled(FALSE);
        settings->put_AreDevToolsEnabled(devUrl_.empty() ? FALSE : TRUE);
    }

    // Listen to UI -> C++ JSON messages
    auto weakLife = std::weak_ptr<SharedState>(webviewLife_);
    EventRegistrationToken failureToken{};
    webview_->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
        [this, weakLife](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
            auto life = weakLife.lock();
            if (!life || !life->alive.load()) return S_OK;
            COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
            if (SUCCEEDED(args->get_ProcessFailedKind(&kind)) &&
                (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED ||
                 kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED)) NotifyUiFailure();
            return S_OK;
        }).Get(), &failureToken);
    webview_->add_WebMessageReceived(
        Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this, weakLife](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                auto life = weakLife.lock();
                if (!life || !life->alive.load()) return S_OK;
                LPWSTR rawJson = nullptr;
                if (SUCCEEDED(args->get_WebMessageAsJson(&rawJson)) && rawJson) {
                    std::string msg = WideToUtf8(rawJson);
                    CoTaskMemFree(rawJson);
                    if (onMessage_) onMessage_(msg);
                }
                return S_OK;
            }
        ).Get(),
        nullptr
    );

    // Map local data dir for local wallpaper thumbnails (https://data.wallpapercc.local/...)
    ComPtr<ICoreWebView2_3> wv3;
    if (SUCCEEDED(webview_.As(&wv3)) && wv3) {
        wv3->SetVirtualHostNameToFolderMapping(
            L"data.wallpapercc.local",
            GetAppDataDir().wstring().c_str(),
            COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW
        );
    }

    if (!devUrl_.empty()) {
        Logger::Info("MainWindow navigating to dev URL: " + devUrl_);
        webview_->Navigate(Utf8ToWide(devUrl_).c_str());
        return;
    }

    auto uiDistDir = LocateUiDistDir();
    if (!uiDistDir.empty() && wv3) {
        wv3->SetVirtualHostNameToFolderMapping(
            L"app.wallpapercc.local",
            uiDistDir.wstring().c_str(),
            COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW
        );
        Logger::Info("MainWindow serving UI from: " + WideToUtf8(uiDistDir.wstring()));
        webview_->Navigate(L"https://app.wallpapercc.local/index.html");
    } else {
        Logger::Warn("MainWindow: Could not locate ui/dist/index.html; showing fallback screen.");
        webview_->NavigateToString(LR"HTML(
<!doctype html><html lang="zh-CN"><head><meta charset="utf-8"><style>
body{margin:0;height:100vh;display:flex;align-items:center;justify-content:center;
background:linear-gradient(135deg,#0f172a,#1e1b4b);color:#e2e8f0;font-family:"Segoe UI Variable","Microsoft YaHei UI",sans-serif;}
.card{padding:32px 40px;border-radius:20px;background:rgba(255,255,255,0.08);border:1px solid rgba(255,255,255,0.2);backdrop-filter:blur(24px);max-width:520px;}
h1{margin:0 0 12px;font-size:22px;}p{margin:0;line-height:1.6;color:#cbd5e1;font-size:14px;}code{background:rgba(0,0,0,0.35);padding:2px 6px;border-radius:6px;}
</style></head><body><div class="card">
<h1>Rotating Black 引擎已启动</h1>
<p>未找到前端构建产物 <code>ui/dist/index.html</code>。请在 <code>ui/</code> 目录执行 <code>npm run build</code>，或使用 <code>--dev-url http://localhost:5173</code> 启动。</p>
</div></body></html>
)HTML");
    }
}

void MainWindow::DestroyWebView() {
    if (webviewLife_) {
        webviewLife_->alive.store(false);
    }
    webviewInitializing_ = false;
    if (controller_) {
        controller_->Close();
        controller_.Reset();
    }
    webview_.Reset();
}

void MainWindow::ResizeWebView() {
    if (!controller_ || !hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    controller_->put_Bounds(rc);
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleWndProc(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT MainWindow::HandleWndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCCALCSIZE: {
            if (wParam == TRUE) {
                if (IsZoomed(hwnd_)) {
                    auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                    UINT dpi = GetDpiForWindow(hwnd_);
                    int frameX = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                    int frameY = GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                    params->rgrc[0].left += frameX;
                    params->rgrc[0].top += frameY;
                    params->rgrc[0].right -= frameX;
                    params->rgrc[0].bottom -= frameY;
                }
                return 0;
            }
            break;
        }
        case WM_NCHITTEST: {
            // Enable native resize edges around frameless window (DPI-aware)
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            RECT rc{};
            GetWindowRect(hwnd_, &rc);
            UINT dpi = GetDpiForWindow(hwnd_);
            int border = MulDiv(6, dpi ? static_cast<int>(dpi) : 96, 96);
            bool left = pt.x < rc.left + border;
            bool right = pt.x >= rc.right - border;
            bool top = pt.y < rc.top + border;
            bool bottom = pt.y >= rc.bottom - border;
            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;
            return HTCLIENT;
        }
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            UINT dpi = (hwnd_ && IsWindow(hwnd_)) ? GetDpiForWindow(hwnd_) : GetDpiForSystem();
            if (dpi == 0) dpi = 96;
            mmi->ptMinTrackSize.x = MulDiv(960, static_cast<int>(dpi), 96);
            mmi->ptMinTrackSize.y = MulDiv(620, static_cast<int>(dpi), 96);
            MONITORINFO mi{sizeof(mi)};
            if (GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi)) {
                mmi->ptMinTrackSize.x = std::min(mmi->ptMinTrackSize.x, mi.rcWork.right - mi.rcWork.left);
                mmi->ptMinTrackSize.y = std::min(mmi->ptMinTrackSize.y, mi.rcWork.bottom - mi.rcWork.top);
            }
            return 0;
        }
        case WM_DPICHANGED: {
            const auto* suggested = reinterpret_cast<const RECT*>(lParam);
            if (suggested) {
                SetWindowPos(hwnd_, nullptr,
                             suggested->left, suggested->top,
                             suggested->right - suggested->left,
                             suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        }
        case WM_ERASEBKGND: {
            // Paint theme-matched erase color to avoid white/dark resize flicker across themes
            HDC hdc = reinterpret_cast<HDC>(wParam);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            FillRect(hdc, &rc, static_cast<HBRUSH>(GetStockObject(isLightTheme_ ? WHITE_BRUSH : BLACK_BRUSH)));
            return 1;
        }
        case WM_SIZE:
            if (controller_) controller_->put_IsVisible(wParam != SIZE_MINIMIZED);
            if (wParam != SIZE_MINIMIZED) ResizeWebView();
            return 0;
        case WM_APP + 42:
            if (!webviewLife_ || !webviewLife_->alive.load()) return 0;
            DestroyWebView();
            env_.Reset();
            if (IsVisible() && MessageBoxW(hwnd_, L"控制面板加载失败。请检查 Microsoft Edge WebView2 运行时，或重试加载。", L"Rotating Black",
                                            MB_RETRYCANCEL | MB_ICONERROR) == IDRETRY) {
                InitWebView();
            } else if (IsVisible()) {
                PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            }
            return 0;
        case WM_CLOSE:
            if (onCloseRequested_) {
                onCloseRequested_();
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace wcc
