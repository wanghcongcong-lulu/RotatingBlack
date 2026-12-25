#include "desktop/MonitorManager.h"
#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <shellscalingapi.h>
#include <algorithm>
#include <sstream>

namespace wcc {

namespace {

struct EnumMonitorEntry {
    HMONITOR hMonitor;
    RECT rcMonitor;
    std::wstring deviceName;
    bool isPrimary;
    double dpiScale;
    int refreshRate;
};

int QueryMonitorRefreshRate(const std::wstring& deviceName) {
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(deviceName.c_str(), ENUM_CURRENT_SETTINGS, &dm) &&
        dm.dmDisplayFrequency >= 30 && dm.dmDisplayFrequency <= 360) {
        return static_cast<int>(dm.dmDisplayFrequency);
    }
    return 60;
}

std::string QueryFriendlyMonitorName(const std::wstring& deviceName, int index, bool isPrimary) {
    DISPLAY_DEVICEW dd{};
    dd.cb = sizeof(dd);
    if (EnumDisplayDevicesW(deviceName.c_str(), 0, &dd, 0)) {
        std::string friendly = Trim(WideToUtf8(dd.DeviceString));
        if (!friendly.empty() && friendly != "Generic PnP Monitor") {
            return isPrimary ? (friendly + " (主显示器)") : friendly;
        }
    }
    std::ostringstream oss;
    oss << "显示器 " << (index + 1);
    if (isPrimary) oss << " (主显示器)";
    return oss.str();
}

BOOL CALLBACK MonitorEnumProc(HMONITOR hMon, HDC, LPRECT, LPARAM lParam) {
    auto* list = reinterpret_cast<std::vector<EnumMonitorEntry>*>(lParam);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return TRUE;

    UINT dpiX = 96, dpiY = 96;
    if (FAILED(GetDpiForMonitor(hMon, MDT_EFFECTIVE_DPI, &dpiX, &dpiY))) {
        dpiX = 96;
    }

    EnumMonitorEntry entry;
    entry.hMonitor = hMon;
    entry.rcMonitor = mi.rcMonitor;
    entry.deviceName = mi.szDevice;
    entry.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    entry.dpiScale = static_cast<double>(dpiX) / 96.0;
    entry.refreshRate = QueryMonitorRefreshRate(entry.deviceName);
    list->push_back(std::move(entry));
    return TRUE;
}

} // namespace

MonitorManager::MonitorManager() {
    Refresh();
}

std::vector<MonitorInfo> MonitorManager::Refresh() {
    // Preserve active wallpaper/pause state by monitor ID across display changes
    std::map<std::string, std::pair<std::string, bool>> prevStates;
    for (const auto& m : monitors_) {
        prevStates[m.id] = {m.activeWallpaperId, m.isPaused};
    }

    std::vector<EnumMonitorEntry> raw;
    EnumDisplayMonitors(nullptr, nullptr, MonitorEnumProc, reinterpret_cast<LPARAM>(&raw));

    // Stable deterministic order: primary first, then left-to-right, top-to-bottom
    std::sort(raw.begin(), raw.end(), [](const EnumMonitorEntry& a, const EnumMonitorEntry& b) {
        if (a.isPrimary != b.isPrimary) return a.isPrimary > b.isPrimary;
        if (a.rcMonitor.left != b.rcMonitor.left) return a.rcMonitor.left < b.rcMonitor.left;
        return a.rcMonitor.top < b.rcMonitor.top;
    });

    monitors_.clear();
    for (size_t i = 0; i < raw.size(); ++i) {
        const auto& r = raw[i];
        MonitorInfo info;
        DISPLAY_DEVICEW device{};
        device.cb = sizeof(device);
        if (EnumDisplayDevicesW(r.deviceName.c_str(), 0, &device, EDD_GET_DEVICE_INTERFACE_NAME) &&
            device.DeviceID[0]) {
            info.id = "DISPLAY:" + WideToUtf8(device.DeviceID);
        } else {
            info.id = "DEVICE:" + WideToUtf8(r.deviceName);
        }
        info.deviceName = WideToUtf8(r.deviceName);
        info.name = QueryFriendlyMonitorName(r.deviceName, static_cast<int>(i), r.isPrimary);
        info.x = r.rcMonitor.left;
        info.y = r.rcMonitor.top;
        info.width = r.rcMonitor.right - r.rcMonitor.left;
        info.height = r.rcMonitor.bottom - r.rcMonitor.top;
        info.dpiScale = r.dpiScale;
        info.refreshRate = r.refreshRate;
        info.isPrimary = r.isPrimary;
        auto it = prevStates.find(info.id);
        if (it != prevStates.end()) {
            info.activeWallpaperId = it->second.first;
            info.isPaused = it->second.second;
        }
        monitors_.push_back(std::move(info));
    }

    Logger::Info("Detected " + std::to_string(monitors_.size()) + " monitor(s).");
    for (const auto& m : monitors_) {
        Logger::Info("  " + m.id + " [" + m.name + "] " + std::to_string(m.width) + "x" +
                     std::to_string(m.height) + " at (" + std::to_string(m.x) + "," +
                     std::to_string(m.y) + ") dpi=" + std::to_string(m.dpiScale) +
                     " @" + std::to_string(m.refreshRate) + "Hz");
    }
    return monitors_;
}

std::optional<MonitorInfo> MonitorManager::FindById(const std::string& id) const {
    for (const auto& m : monitors_) {
        if (m.id == id) return m;
    }
    return std::nullopt;
}

std::string MonitorManager::GetPrimaryMonitorId() const {
    for (const auto& m : monitors_) {
        if (m.isPrimary) return m.id;
    }
    return monitors_.empty() ? "" : monitors_.front().id;
}

void MonitorManager::SetActiveWallpaper(const std::string& monitorId, const std::string& wallpaperId, bool isPaused) {
    for (auto& m : monitors_) {
        if (m.id == monitorId) {
            m.activeWallpaperId = wallpaperId;
            m.isPaused = isPaused;
            break;
        }
    }
}

void MonitorManager::SetPaused(const std::string& monitorId, bool isPaused) {
    for (auto& m : monitors_) {
        if (m.id == monitorId) {
            m.isPaused = isPaused;
            break;
        }
    }
}

} // namespace wcc
