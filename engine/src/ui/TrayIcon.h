#pragma once

#include <windows.h>
#include <shellapi.h>
#include <functional>

namespace wcc {

constexpr UINT WM_WCC_TRAY = WM_APP + 10;

struct TrayCallbacks {
    std::function<void()> onOpenMainWindow;
    std::function<void()> onTogglePauseAll;
    std::function<void()> onNextPlaylist;
    std::function<void()> onExit;
    std::function<bool()> isPausedQuery;
};

class TrayIcon {
public:
    TrayIcon();
    ~TrayIcon();

    bool Create(HWND ownerHwnd, TrayCallbacks callbacks);
    void Destroy();
    bool Available() const { return added_; }
    void RecreateAfterExplorerRestart();

    bool HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

private:
    void ShowContextMenu();

    HWND ownerHwnd_ = nullptr;
    NOTIFYICONDATAW nid_{};
    bool added_ = false;
    TrayCallbacks callbacks_;
};

} // namespace wcc
