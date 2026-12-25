#include "system/ActivityMonitor.h"
#include "utils/StringUtil.h"

#include <dwmapi.h>
#include <cmath>

namespace wcc {

ActivityMonitor::ActivityMonitor() : selfPid_(GetCurrentProcessId()) {}

ActivityState ActivityMonitor::Poll(bool checkFullscreen, bool checkMaximized) const {
    ActivityState state;
    if (!checkFullscreen && !checkMaximized) return state;

    HWND fg = GetForegroundWindow();
    if (!fg || !IsWindowVisible(fg) || IsIconic(fg)) return state;

    // Ignore our own process windows (WallpaperCC control panel / host)
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid == selfPid_) return state;

    // Ignore Windows shell / desktop / taskbar windows
    wchar_t cls[128]{};
    GetClassNameW(fg, cls, static_cast<int>(std::size(cls)));
    std::wstring clsName(cls);
    if (clsName == L"Progman" ||
        clsName == L"WorkerW" ||
        clsName == L"Shell_TrayWnd" ||
        clsName == L"Shell_SecondaryTrayWnd" ||
        clsName == L"Windows.UI.Core.CoreWindow" ||
        clsName == L"NotifyIconOverflowWindow" ||
        clsName == L"TaskListThumbnailWnd") {
        return state;
    }

    // Ignore tool windows and cloaked UWP background windows
    LONG_PTR exStyle = GetWindowLongPtrW(fg, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) != 0) return state;

    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(fg, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
        return state;
    }

    HMONITOR hMon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return state;

    state.deviceName = WideToUtf8(mi.szDevice);
    RECT wr{};
    if (!GetWindowRect(fg, &wr)) return state;

    // Check fullscreen: window rect covers the entire monitor rect (within 2px tolerance)
    bool coversMonitor =
        wr.left <= mi.rcMonitor.left + 2 &&
        wr.top <= mi.rcMonitor.top + 2 &&
        wr.right >= mi.rcMonitor.right - 2 &&
        wr.bottom >= mi.rcMonitor.bottom - 2;

    if (coversMonitor) {
        state.fullscreenDetected = true;
    }

    // Check maximized: IsZoomed
    if (IsZoomed(fg)) {
        state.maximizedDetected = true;
    }

    if (checkFullscreen && state.fullscreenDetected) {
        state.reason = "fullscreen";
    } else if (checkMaximized && state.maximizedDetected) {
        state.reason = "maximized";
    }
    return state;
}

} // namespace wcc
