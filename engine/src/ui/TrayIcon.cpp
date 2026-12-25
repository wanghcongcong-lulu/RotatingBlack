#include "ui/TrayIcon.h"
#include "utils/Logger.h"

namespace wcc {

namespace {
constexpr UINT kTrayIconId = 1;
constexpr UINT kCmdOpen = 40001;
constexpr UINT kCmdTogglePause = 40002;
constexpr UINT kCmdNextPlaylist = 40003;
constexpr UINT kCmdExit = 40004;
} // namespace

TrayIcon::TrayIcon() = default;

TrayIcon::~TrayIcon() {
    Destroy();
}

bool TrayIcon::Create(HWND ownerHwnd, TrayCallbacks callbacks) {
    ownerHwnd_ = ownerHwnd;
    callbacks_ = std::move(callbacks);

    ZeroMemory(&nid_, sizeof(nid_));
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = ownerHwnd_;
    nid_.uID = kTrayIconId;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = WM_WCC_TRAY;

    HICON hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101));
    if (!hIcon) hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    nid_.hIcon = hIcon;
    wcscpy_s(nid_.szTip, L"Rotating Black · 动态壁纸引擎");

    added_ = Shell_NotifyIconW(NIM_ADD, &nid_) == TRUE;
    if (added_) {
        nid_.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid_);
    } else {
        Logger::Warn("TrayIcon: Shell_NotifyIconW(NIM_ADD) failed.");
    }
    return added_;
}

void TrayIcon::RecreateAfterExplorerRestart() {
    if (!ownerHwnd_) return;
    added_ = Shell_NotifyIconW(NIM_ADD, &nid_) == TRUE;
    if (added_) {
        nid_.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid_);
    }
}

void TrayIcon::Destroy() {
    if (added_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        added_ = false;
    }
}

bool TrayIcon::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_WCC_TRAY) {
        UINT ev = LOWORD(lParam);
        if (ev == WM_LBUTTONDBLCLK || ev == NIN_SELECT) {
            if (callbacks_.onOpenMainWindow) callbacks_.onOpenMainWindow();
            return true;
        }
        if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
            ShowContextMenu();
            return true;
        }
        return true;
    }

    if (msg == WM_COMMAND) {
        UINT cmd = LOWORD(wParam);
        switch (cmd) {
            case kCmdOpen:
                if (callbacks_.onOpenMainWindow) callbacks_.onOpenMainWindow();
                return true;
            case kCmdTogglePause:
                if (callbacks_.onTogglePauseAll) callbacks_.onTogglePauseAll();
                return true;
            case kCmdNextPlaylist:
                if (callbacks_.onNextPlaylist) callbacks_.onNextPlaylist();
                return true;
            case kCmdExit:
                if (callbacks_.onExit) callbacks_.onExit();
                return true;
            default:
                break;
        }
    }

    return false;
}

void TrayIcon::ShowContextMenu() {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    bool paused = callbacks_.isPausedQuery ? callbacks_.isPausedQuery() : false;

    AppendMenuW(menu, MF_STRING, kCmdOpen, L"打开主界面");
    AppendMenuW(menu, MF_STRING, kCmdTogglePause, paused ? L"恢复所有壁纸" : L"暂停所有壁纸");
    AppendMenuW(menu, MF_STRING, kCmdNextPlaylist, L"切换下一张轮播");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdExit, L"退出 Rotating Black");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(ownerHwnd_);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, ownerHwnd_, nullptr);
    PostMessageW(ownerHwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

} // namespace wcc
