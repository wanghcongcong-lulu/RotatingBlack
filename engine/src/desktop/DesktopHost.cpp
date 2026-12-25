#include "desktop/DesktopHost.h"
#include "desktop/MonitorManager.h"
#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <shobjidl.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cmath>
#include <filesystem>
#include <sstream>

namespace wcc {

using Microsoft::WRL::ComPtr;

namespace {
constexpr wchar_t kHostWindowClass[] = L"WallpaperCC_DesktopHostWnd";
bool g_hostClassRegistered = false;

struct WorkerWSearchCtx {
    HWND defViewOwner = nullptr;
    HWND defView = nullptr;
    HWND targetWorkerW = nullptr;
};

BOOL CALLBACK EnumWindowsFindWorkerW(HWND topHandle, LPARAM lParam) {
    auto* ctx = reinterpret_cast<WorkerWSearchCtx*>(lParam);
    HWND defView = FindWindowExW(topHandle, nullptr, L"SHELLDLL_DefView", nullptr);
    if (defView != nullptr) {
        ctx->defViewOwner = topHandle;
        ctx->defView = defView;
        ctx->targetWorkerW = FindWindowExW(nullptr, topHandle, L"WorkerW", nullptr);
        return FALSE;
    }
    return TRUE;
}

DESKTOP_WALLPAPER_POSITION ToDesktopPosition(ScaleMode mode) {
    switch (mode) {
        case ScaleMode::Fit: return DWPOS_FIT;
        case ScaleMode::Stretch: return DWPOS_STRETCH;
        case ScaleMode::Fill:
        default: return DWPOS_FILL;
    }
}

struct MatchedDesktopMonitor {
    std::wstring deviceId; // empty -> use nullptr (all/single active monitor)
    UINT activeCount = 0;
};

MatchedDesktopMonitor MatchDesktopWallpaperMonitor(IDesktopWallpaper* dw, const MonitorInfo& monitor) {
    MatchedDesktopMonitor out;
    if (!dw) return out;
    UINT count = 0;
    if (FAILED(dw->GetMonitorDevicePathCount(&count)) || count == 0) return out;

    std::wstring exactId;
    for (UINT i = 0; i < count; ++i) {
        LPWSTR devId = nullptr;
        if (FAILED(dw->GetMonitorDevicePathAt(i, &devId)) || !devId) continue;
        std::wstring idStr(devId);
        CoTaskMemFree(devId);

        RECT rc{};
        if (FAILED(dw->GetMonitorRECT(idStr.c_str(), &rc))) {
            // Skip disconnected / inactive monitor slots!
            continue;
        }
        int rw = rc.right - rc.left;
        int rh = rc.bottom - rc.top;
        if (rw <= 0 || rh <= 0) {
            continue;
        }

        ++out.activeCount;

        if (std::abs(rc.left - monitor.x) <= 4 &&
            std::abs(rc.top - monitor.y) <= 4 &&
            std::abs(rw - monitor.width) <= 4 &&
            std::abs(rh - monitor.height) <= 4) {
            exactId = idStr;
        }
    }

    if (out.activeCount <= 1) {
        // Single active monitor: use nullptr + SPI so Windows updates primary TranscodedWallpaper immediately
        out.deviceId.clear();
    } else if (!exactId.empty()) {
        out.deviceId = exactId;
    }
    return out;
}

} // namespace

DesktopHost::DesktopHost() = default;

DesktopHost::~DesktopHost() = default;

bool DesktopHost::IsAnimatedImageFile(const std::wstring& imagePath) {
    ComPtr<IWICImagingFactory> wicFactory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wicFactory)))) {
        return false;
    }
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wicFactory->CreateDecoderFromFilename(
            imagePath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder))) {
        return false;
    }
    UINT frameCount = 0;
    if (SUCCEEDED(decoder->GetFrameCount(&frameCount)) && frameCount > 1) {
        return true;
    }
    return false;
}

void DesktopHost::EnsureWindowClassRegistered() {
    if (g_hostClassRegistered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = HostWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = kHostWindowClass;
    RegisterClassExW(&wc);
    g_hostClassRegistered = true;
}

LRESULT CALLBACK DesktopHost::HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

bool DesktopHost::Initialize() {
    EnsureWindowClassRegistered();

    progmanHwnd_ = FindWindowW(L"Progman", nullptr);
    if (!progmanHwnd_) {
        Logger::Error("DesktopHost: Could not find Progman window.");
        mode_ = DesktopAttachMode::Unknown;
        modeString_ = "Progman-NotFound";
        return false;
    }

    DWORD_PTR result = 0;
    SendMessageTimeoutW(progmanHwnd_, 0x052C, 0xD, 0x1, SMTO_NORMAL, 1000, &result);

    HWND directDefView = FindWindowExW(progmanHwnd_, nullptr, L"SHELLDLL_DefView", nullptr);
    HWND directWorkerW = FindWindowExW(progmanHwnd_, nullptr, L"WorkerW", nullptr);

    if (directDefView != nullptr && (directWorkerW != nullptr || GetWindowsBuildNumber() >= 26000)) {
        mode_ = DesktopAttachMode::Win11RaisedDesktop;
        modeString_ = "Win11-24H2+ RaisedDesktop";
        parentHwnd_ = progmanHwnd_;
        defViewHwnd_ = directDefView;
        childWorkerWHwnd_ = directWorkerW;

        std::ostringstream oss;
        oss << "DesktopHost initialized in Win11-24H2+ RaisedDesktop mode "
            << "(Progman=0x" << std::hex << reinterpret_cast<uintptr_t>(progmanHwnd_)
            << ", DefView=0x" << reinterpret_cast<uintptr_t>(defViewHwnd_)
            << ", ChildWorkerW=0x" << reinterpret_cast<uintptr_t>(childWorkerWHwnd_) << ")";
        Logger::Info(oss.str());
        return true;
    }

    WorkerWSearchCtx ctx{};
    EnumWindows(EnumWindowsFindWorkerW, reinterpret_cast<LPARAM>(&ctx));

    if (!ctx.targetWorkerW) {
        SendMessageTimeoutW(progmanHwnd_, 0x052C, 0, 0, SMTO_NORMAL, 1000, &result);
        ctx = {};
        EnumWindows(EnumWindowsFindWorkerW, reinterpret_cast<LPARAM>(&ctx));
    }

    if (ctx.targetWorkerW) {
        mode_ = DesktopAttachMode::ClassicWorkerW;
        modeString_ = "Classic-WorkerW";
        parentHwnd_ = ctx.targetWorkerW;
        defViewHwnd_ = ctx.defView;
        childWorkerWHwnd_ = nullptr;

        std::ostringstream oss;
        oss << "DesktopHost initialized in Classic-WorkerW mode "
            << "(WorkerW=0x" << std::hex << reinterpret_cast<uintptr_t>(parentHwnd_)
            << ", DefView=0x" << reinterpret_cast<uintptr_t>(defViewHwnd_) << ")";
        Logger::Info(oss.str());
        return true;
    }

    mode_ = DesktopAttachMode::Win11RaisedDesktop;
    modeString_ = directDefView ? "Win11-24H2+ RaisedDesktop" : "Progman-Fallback";
    parentHwnd_ = progmanHwnd_;
    defViewHwnd_ = directDefView;
    childWorkerWHwnd_ = directWorkerW;
    Logger::Warn("DesktopHost using fallback mode: " + modeString_);
    return true;
}

HWND DesktopHost::CreateHostWindowForMonitor(const MonitorInfo& monitor, HWND currentHost) {
    EnsureWindowClassRegistered();
    if (!parentHwnd_ || !IsWindow(parentHwnd_)) {
        if (!Initialize()) return nullptr;
    }

    // Use WS_EX_LAYERED on Win11 24H2/26H2 RaisedDesktop (Progman has WS_EX_NOREDIRECTIONBITMAP
    // and SHELLDLL_DefView has WS_EX_LAYERED). DirectComposition visuals (VideoRenderer), WebView2
    // (WebRenderer), and Direct2D (ImageRenderer) all composite cleanly in this layered child!
    DWORD exStyle = WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_NOPARENTNOTIFY;
    if (mode_ == DesktopAttachMode::Win11RaisedDesktop) {
        exStyle |= WS_EX_LAYERED;
    }

    // Never expose a monitor-sized top-level popup to shell or dock window trackers.
    DWORD style = WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;

    HWND hwnd = CreateWindowExW(
        exStyle,
        kHostWindowClass,
        L"Rotating Black Host",
        style,
        0, 0, 0, 0,
        parentHwnd_,
        nullptr,
        GetModuleHandleW(nullptr),
        nullptr
    );

    if (!hwnd) {
        Logger::Error("DesktopHost: CreateWindowExW failed, err=" + std::to_string(GetLastError()));
        return nullptr;
    }

    if (!AttachWindowToDesktop(hwnd, monitor, currentHost)) {
        DestroyWindow(hwnd);
        return nullptr;
    }

    return hwnd;
}

bool DesktopHost::IsHostInDesktopLayer(HWND hwnd) const {
    if (!hwnd || !parentHwnd_ || GetAncestor(hwnd, GA_PARENT) != parentHwnd_ ||
        !(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD)) return false;
    if (mode_ != DesktopAttachMode::Win11RaisedDesktop) return true;

    // GetWindow walks siblings from front to back. Other displays may have hosts here too.
    bool behindIcons = !defViewHwnd_;
    bool foundHost = false;
    for (HWND child = GetTopWindow(parentHwnd_); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (child == defViewHwnd_) behindIcons = true;
        if (child == hwnd) {
            if (!behindIcons) return false;
            foundHost = true;
        }
        if (child == childWorkerWHwnd_) return foundHost;
    }
    return foundHost && !childWorkerWHwnd_;
}

bool DesktopHost::AttachWindowToDesktop(HWND hwnd, const MonitorInfo& monitor, HWND currentHost) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    if (!parentHwnd_ || !IsWindow(parentHwnd_)) {
        if (!Initialize()) return false;
    }

    if (mode_ == DesktopAttachMode::Win11RaisedDesktop) {
        if (!defViewHwnd_ || !IsWindow(defViewHwnd_)) {
            defViewHwnd_ = FindWindowExW(progmanHwnd_, nullptr, L"SHELLDLL_DefView", nullptr);
        }
        if (!childWorkerWHwnd_ || !IsWindow(childWorkerWHwnd_)) {
            childWorkerWHwnd_ = FindWindowExW(progmanHwnd_, nullptr, L"WorkerW", nullptr);
        }
        LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if ((ex & WS_EX_LAYERED) == 0) {
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_LAYERED);
        }
        if (!SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA)) {
            Logger::Error("DesktopHost: layered child setup failed, err=" + std::to_string(GetLastError()));
            return false;
        }
    }

    POINT pt{ monitor.x, monitor.y };
    if (!ScreenToClient(parentHwnd_, &pt)) {
        int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        pt.x = monitor.x - vx;
        pt.y = monitor.y - vy;
    }

    if (GetAncestor(hwnd, GA_PARENT) != parentHwnd_) {
        SetParent(hwnd, parentHwnd_);
        if (GetAncestor(hwnd, GA_PARENT) != parentHwnd_) {
            Logger::Error("DesktopHost: could not reparent wallpaper to the desktop");
            return false;
        }
    }

    HWND insertAfter = HWND_TOP;
    // Stage below the active renderer in one operation. Moving WorkerW immediately
    // below the candidate would bury every existing host, including other displays.
    if (currentHost && IsHostInDesktopLayer(currentHost)) {
        insertAfter = currentHost;
    } else if (mode_ == DesktopAttachMode::Win11RaisedDesktop && defViewHwnd_ && IsWindow(defViewHwnd_)) {
        insertAfter = defViewHwnd_;
    }

    BOOL ok = SetWindowPos(
        hwnd,
        insertAfter,
        pt.x,
        pt.y,
        monitor.width,
        monitor.height,
        SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED
    );

    if (!ok) {
        Logger::Warn("DesktopHost: SetWindowPos returned FALSE, err=" + std::to_string(GetLastError()));
        return false;
    }

    if (!IsHostInDesktopLayer(hwnd)) {
        Logger::Error("DesktopHost: wallpaper is outside the desktop background layer");
        return false;
    }
    UpdateWindow(hwnd);

    Logger::Info("DesktopHost: Attached host HWND for " + monitor.id +
                 " at client (" + std::to_string(pt.x) + "," + std::to_string(pt.y) + ") " +
                 std::to_string(monitor.width) + "x" + std::to_string(monitor.height) +
                 " mode=" + modeString_);
    return true;
}

bool DesktopHost::ReattachHostWindow(HWND hwnd, const MonitorInfo& monitor) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    Initialize();
    return AttachWindowToDesktop(hwnd, monitor);
}

void DesktopHost::DestroyHostWindow(HWND hwnd) {
    if (hwnd && IsWindow(hwnd)) {
        ShowWindow(hwnd, SW_HIDE);
        DestroyWindow(hwnd);
    }
}

void DesktopHost::RefreshDesktop() {
    if (progmanHwnd_ && IsWindow(progmanHwnd_)) {
        RedrawWindow(progmanHwnd_, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    }
    if (parentHwnd_ && IsWindow(parentHwnd_) && parentHwnd_ != progmanHwnd_) {
        RedrawWindow(parentHwnd_, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    }

    // Repainting must not reapply a global wallpaper across independent displays.
}

bool DesktopHost::SetStaticWallpaperForMonitor(const MonitorInfo& monitor,
                                               const std::wstring& imagePath,
                                               ScaleMode scaleMode, StaticWallpaperBackup* backup) {
    std::error_code ec;
    std::filesystem::path absPath = std::filesystem::weakly_canonical(std::filesystem::path(imagePath), ec);
    std::wstring finalPath = ec ? imagePath : absPath.wstring();
    if (!std::filesystem::exists(finalPath, ec)) {
        Logger::Error("DesktopHost: Static wallpaper file does not exist: " + WideToUtf8(finalPath));
        return false;
    }

    ComPtr<IDesktopWallpaper> dw;
    HRESULT hr = CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dw));
    bool appliedViaCom = false;
    UINT activeMonitorCount = 1;
    auto remember = [&](const std::wstring& current) {
        const auto original = backup ? Utf8ToWide(backup->OriginalFor(WideToUtf8(current))) : current;
        originalWallpaperByMonitor_.try_emplace(monitor.id, original);
    };
    auto commit = [&] {
        const auto it = originalWallpaperByMonitor_.find(monitor.id);
        if (backup && it != originalWallpaperByMonitor_.end()) {
            *backup = {WideToUtf8(it->second), WideToUtf8(finalPath)};
        }
        return true;
    };

    if (SUCCEEDED(hr) && dw) {
        auto matched = MatchDesktopWallpaperMonitor(dw.Get(), monitor);
        activeMonitorCount = std::max<UINT>(matched.activeCount, GetSystemMetrics(SM_CMONITORS));
        if (activeMonitorCount > 1 && matched.deviceId.empty()) {
            Logger::Warn("DesktopHost: cannot identify the requested display.");
            return false;
        }

        if (originalWallpaperByMonitor_.find(monitor.id) == originalWallpaperByMonitor_.end()) {
            LPWSTR orig = nullptr;
            const auto hrRead = dw->GetWallpaper(matched.deviceId.empty() ? nullptr : matched.deviceId.c_str(), &orig);
            if (hrRead == S_OK && orig) remember(orig);
            if (orig) CoTaskMemFree(orig);
            if (!originalWallpaperByMonitor_.contains(monitor.id) && activeMonitorCount > 1) {
                Logger::Warn("DesktopHost: could not read the target display's original wallpaper.");
                return false;
            }
        }
        desktopDeviceIdByMonitor_[monitor.id] = matched.deviceId;

        if (!originalWallpaperByMonitor_.contains(monitor.id)) {
            wchar_t current[MAX_PATH * 2]{};
            if (!SystemParametersInfoW(SPI_GETDESKWALLPAPER, static_cast<UINT>(std::size(current)), current, 0)) return false;
            remember(current);
        }
        dw->SetPosition(ToDesktopPosition(scaleMode));
        hr = dw->SetWallpaper(matched.deviceId.empty() ? nullptr : matched.deviceId.c_str(), finalPath.c_str());
        if (SUCCEEDED(hr)) {
            appliedViaCom = true;
            Logger::Info("DesktopHost: Applied native IDesktopWallpaper for " + monitor.id +
                         " (activeMonitors=" + std::to_string(activeMonitorCount) +
                         ", target=" + (matched.deviceId.empty() ? std::string("ALL/PRIMARY") : WideToUtf8(matched.deviceId)) +
                         ") -> " + WideToUtf8(finalPath));
        } else {
            Logger::Warn("DesktopHost: IDesktopWallpaper::SetWallpaper failed hr=" + std::to_string(hr) + ", falling back to SPI");
        }
    }

    // For single active monitor (or if COM failed), also call SPI_SETDESKWALLPAPER + RedrawWindow(Progman)
    // so Windows 11 immediately updates TranscodedWallpaper and repaints the live desktop behind icons!
    if (!appliedViaCom && (activeMonitorCount > 1 || GetSystemMetrics(SM_CMONITORS) > 1)) return false;
    if (activeMonitorCount <= 1) {
        if (originalWallpaperByMonitor_.find(monitor.id) == originalWallpaperByMonitor_.end()) {
            wchar_t spiOrig[MAX_PATH * 2]{};
            if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, static_cast<UINT>(std::size(spiOrig)), spiOrig, 0)) {
                remember(spiOrig);
            } else return false;
        }
        BOOL ok = SystemParametersInfoW(
            SPI_SETDESKWALLPAPER,
            0,
            const_cast<wchar_t*>(finalPath.c_str()),
            SPIF_UPDATEINIFILE | SPIF_SENDCHANGE
        );
        if (progmanHwnd_ && IsWindow(progmanHwnd_)) {
            RedrawWindow(progmanHwnd_, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        }
        if (ok || appliedViaCom) {
            Logger::Info("DesktopHost: Confirmed SPI_SETDESKWALLPAPER + Progman redraw -> " + WideToUtf8(finalPath));
            return commit();
        }
        Logger::Error("DesktopHost: SPI_SETDESKWALLPAPER failed, err=" + std::to_string(GetLastError()));
        return false;
    }

    if (progmanHwnd_ && IsWindow(progmanHwnd_)) {
        RedrawWindow(progmanHwnd_, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    }
    return appliedViaCom && commit();
}

bool DesktopHost::SetStaticWallpaperPosition(ScaleMode scaleMode) {
    ComPtr<IDesktopWallpaper> dw;
    if (SUCCEEDED(CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dw))) && dw) {
        return SUCCEEDED(dw->SetPosition(ToDesktopPosition(scaleMode)));
    }
    return false;
}

bool DesktopHost::RestoreOriginalStaticWallpaper(const std::string& monitorId) {
    auto it = originalWallpaperByMonitor_.find(monitorId);
    if (it == originalWallpaperByMonitor_.end()) return true;

    // A single-display SPI fallback must never target a replacement monitor.
    if (!MonitorManager().FindById(monitorId)) return false;
    std::wstring origPath = it->second;
    std::wstring devId;
    auto dit = desktopDeviceIdByMonitor_.find(monitorId);
    if (dit != desktopDeviceIdByMonitor_.end()) devId = dit->second;

    if (devId.empty() && GetSystemMetrics(SM_CMONITORS) > 1) return false;
    bool restored = false;
    ComPtr<IDesktopWallpaper> dw;
    if (SUCCEEDED(CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dw))) && dw) {
        restored = SUCCEEDED(dw->SetWallpaper(devId.empty() ? nullptr : devId.c_str(), origPath.c_str()));
    }
    if (!restored && devId.empty()) {
        restored = SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, origPath.data(),
                                          SPIF_UPDATEINIFILE | SPIF_SENDCHANGE) != FALSE;
    }
    if (!restored) return false;
    desktopDeviceIdByMonitor_.erase(monitorId);
    if (progmanHwnd_ && IsWindow(progmanHwnd_)) {
        RedrawWindow(progmanHwnd_, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    }
    Logger::Info("DesktopHost: Restored original static wallpaper for " + monitorId);
    originalWallpaperByMonitor_.erase(it);
    return true;
}

bool DesktopHost::RestoreAllOriginalStaticWallpapers() {
    std::vector<std::string> ids;
    for (const auto& [k, _] : originalWallpaperByMonitor_) ids.push_back(k);
    for (const auto& id : ids) RestoreOriginalStaticWallpaper(id);
    return originalWallpaperByMonitor_.empty();
}

} // namespace wcc
