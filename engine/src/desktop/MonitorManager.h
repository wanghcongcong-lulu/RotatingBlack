#pragma once

#include "core/Types.h"
#include <windows.h>
#include <vector>
#include <optional>
#include <string>

namespace wcc {

class MonitorManager {
public:
    MonitorManager();

    // Re-enumerates all active displays
    std::vector<MonitorInfo> Refresh();

    const std::vector<MonitorInfo>& GetMonitors() const { return monitors_; }
    std::optional<MonitorInfo> FindById(const std::string& id) const;
    std::string GetPrimaryMonitorId() const;

    void SetActiveWallpaper(const std::string& monitorId, const std::string& wallpaperId, bool isPaused);
    void SetPaused(const std::string& monitorId, bool isPaused);

private:
    std::vector<MonitorInfo> monitors_;
};

} // namespace wcc
