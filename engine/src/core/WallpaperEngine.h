#pragma once

#include "core/Storage.h"
#include "core/Types.h"
#include "desktop/DesktopHost.h"
#include "desktop/MonitorManager.h"
#include "renderers/IWallpaperRenderer.h"
#include "system/ActivityMonitor.h"
#include "system/LoopbackAudio.h"
#include <set>
#include "system/CacheManager.h"
#include "system/DownloadManager.h"
#include "system/AppUpdate.h"
#include "system/PlaylistScheduler.h"
#include "ui/MainWindow.h"
#include "ui/TrayIcon.h"

#include <windows.h>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <vector>

namespace wcc {

struct EngineOptions {
    std::string devUrl;
    bool startMinimized = false;
    bool smokeTest = false;
    std::string testVideoPath;
    std::string testImagePath;
    std::string testWebDir;
    std::string testDownloadStoreUrl;
    std::string testPublicUrl;
    int holdMs = 0;
};

class WallpaperEngine {
public:
    WallpaperEngine();
    ~WallpaperEngine();

    bool Initialize(const EngineOptions& options);
    int RunMessageLoop();
    int RunSmokeTest(const EngineOptions& options);
    void Shutdown();

    void ActivateMainWindow();

private:
#ifdef WCC_TESTING
    friend struct EngineFlowTests;
#endif
    struct MonitorSession {
        std::string monitorId;
        std::string wallpaperId;
        ULONGLONG started = 0;
        bool audioReactive = false;
        bool recordUse = true;
        HWND hostHwnd = nullptr;
        std::unique_ptr<IWallpaperRenderer> renderer;
    };

    static LRESULT CALLBACK DispatcherWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleDispatcherMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    bool CreateDispatcherWindow();
    void PostUiTask(std::function<void()> task);
    void DrainUiTasks();

    // IPC handling
    void OnUiMessage(const std::string& rawJson);
    json DispatchAction(const std::string& action, const json& payload, std::string& outError);
    void SendResponse(const std::string& id, bool ok, const json& data, const std::string& error);
    void EmitEvent(const std::string& eventName, const json& payload);
    void EmitStateChanged();
    void EmitLibraryChanged();
    void EmitToast(const std::string& level, const std::string& message);

    // Core wallpaper operations
    bool ApplyWallpaperToMonitor(const std::string& monitorId, const std::string& wallpaperId, std::string& outError,
                                 bool reload = false, bool recordUse = true);
    void RecordWallpaperUse(const std::string& wallpaperId);
    json RemoveWallpapers(const json& payload, std::string& error);
    void RestoreStaticBackground(const std::string& id);
    void StopMonitorSession(const std::string& monitorId, bool cancelPending = true);
    void StopAllSessions(bool refreshDesktop);
    void ApplyEffectivePauseState();
    void HandleDisplayOrExplorerChange();
    void OnActivityTick();
    void PersistPlaybackSettings();
    void OnPlaylistTick();
    void OnMainWindowCloseRequested();

    const WallpaperItem* FindLibraryItem(const std::string& id) const;
    WallpaperItem* FindLibraryItemMutable(const std::string& id);
    AppInfo BuildAppInfo() const;
    json BuildMonitorsJson() const;
    json BuildLibraryJson() const;
    json BuildPlaylistsJson() const;
    json BuildDownloadTasksJson() const;
    void OnPlaybackTick();
    void UpdatePlaybackTimer();
    void CancelPending(const std::string& monitorId);
    bool EffectivePaused(const std::string& id) const { return userPausedAll_ || autoPaused_.contains(id); }

    EngineOptions options_;
    Storage storage_;
    DesktopHost desktopHost_;
    MonitorManager monitorManager_;
    ActivityMonitor activityMonitor_;
    CacheManager cacheManager_;
    DownloadManager downloadManager_;
    AppUpdate update_;
    PlaylistScheduler playlistScheduler_;
    MainWindow mainWindow_;
    TrayIcon trayIcon_;

    AppSettings settings_;
    std::vector<WallpaperItem> library_;
    std::map<std::string, MonitorSession> sessions_;
    std::map<std::string, std::string> staticActiveByMonitor_;

    std::map<std::string, MonitorSession> pending_;
    std::set<std::string> autoPaused_;
    LoopbackAudio audio_;
    bool locked_ = false;
    bool displayOff_ = false;
    HPOWERNOTIFY powerNotification_ = nullptr;
    bool pointerDown_ = false;
    POINT previousPointer_{-1,-1};
    bool userPausedAll_ = false;
    std::string autoPausedReason_;
    bool mediaStarted_ = false;
    bool initialized_ = false;
    bool shuttingDown_ = false;

    HWND dispatcherHwnd_ = nullptr;
    UINT msgTaskbarCreated_ = 0;

    std::mutex taskMutex_;
    std::queue<std::function<void()>> taskQueue_;
};

} // namespace wcc
