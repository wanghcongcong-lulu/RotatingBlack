#pragma once

#include "core/Types.h"
#include <windows.h>
#include <map>
#include <string>

namespace wcc {

enum class DesktopAttachMode {
    Unknown,
    ClassicWorkerW,
    Win11RaisedDesktop
};

class DesktopHost {
public:
    DesktopHost();
    ~DesktopHost();

    // Detects Progman / WorkerW / SHELLDLL_DefView hierarchy (Win10 + Win11 24H2/26H2+)
    bool Initialize();

    // Creates a wallpaper host window attached behind desktop icons for the given monitor
    HWND CreateHostWindowForMonitor(const MonitorInfo& monitor, HWND currentHost = nullptr);

    // Recheck the desktop layers after asynchronous loading, before retiring the old renderer.
    bool IsHostInDesktopLayer(HWND hwnd) const;

    // Repositions an existing host window after display/DPI changes or explorer restart
    bool ReattachHostWindow(HWND hwnd, const MonitorInfo& monitor);

    // Destroys a host window cleanly
    void DestroyHostWindow(HWND hwnd);

    // Forces Windows desktop wallpaper repaint so no stale frame remains after stopping/exiting
    void RefreshDesktop();

    // Native static wallpaper API via Windows IDesktopWallpaper (with SPI fallback)
    bool SetStaticWallpaperForMonitor(const MonitorInfo& monitor, const std::wstring& imagePath, ScaleMode scaleMode,
                                      StaticWallpaperBackup* backup = nullptr);
    bool SetStaticWallpaperPosition(ScaleMode scaleMode);
    bool RestoreOriginalStaticWallpaper(const std::string& monitorId);
    bool RestoreAllOriginalStaticWallpapers();

    // Inspects image file frame count via WIC (>1 means animated GIF/WebP)
    static bool IsAnimatedImageFile(const std::wstring& imagePath);

    DesktopAttachMode GetMode() const { return mode_; }
    std::string GetModeString() const { return modeString_; }
    HWND GetParentHwnd() const { return parentHwnd_; }
    HWND GetDefViewHwnd() const { return defViewHwnd_; }

private:
#ifdef WCC_TESTING
    friend struct EngineFlowTests;
#endif
    static void EnsureWindowClassRegistered();
    static LRESULT CALLBACK HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    bool AttachWindowToDesktop(HWND hwnd, const MonitorInfo& monitor, HWND currentHost = nullptr);

    DesktopAttachMode mode_ = DesktopAttachMode::Unknown;
    std::string modeString_ = "Uninitialized";
    HWND progmanHwnd_ = nullptr;
    HWND parentHwnd_ = nullptr;
    HWND defViewHwnd_ = nullptr;
    HWND childWorkerWHwnd_ = nullptr;

    // Stores original static wallpaper path per monitorId before our first static override
    std::map<std::string, std::wstring> originalWallpaperByMonitor_;
    std::map<std::string, std::wstring> desktopDeviceIdByMonitor_;
};

} // namespace wcc
