#pragma once

#include <windows.h>
#include <string>

namespace wcc {

struct ActivityState {
    std::string deviceName;
    bool fullscreenDetected = false;
    bool maximizedDetected = false;
    std::string reason; // "" | "fullscreen" | "maximized"
};

class ActivityMonitor {
public:
    ActivityMonitor();

    // Evaluates current foreground window state against monitor rects
    ActivityState Poll(bool checkFullscreen, bool checkMaximized) const;

private:
    DWORD selfPid_ = 0;
};

} // namespace wcc
