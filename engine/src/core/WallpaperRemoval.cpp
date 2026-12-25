#include "core/WallpaperEngine.h"
#include "core/WallpaperFiles.h"
#include "utils/StringUtil.h"

namespace wcc {
json WallpaperEngine::RemoveWallpapers(const json& payload, std::string& error) {
    const auto ids = payload.at("wallpaperIds").get<std::vector<std::string>>();
    const bool permanent = payload.value("deleteFiles", false);
    std::map<std::string, std::string> confirmed;
    for (const auto& video : payload.value("originalVideos", json::array())) {
        confirmed.emplace(video.at("id").get<std::string>(), video.at("path").get<std::string>());
    }
    std::set<std::string> seen, removed, tasks;
    std::map<std::string, RemovalFiles> files;
    auto failures = json::array(), warnings = json::array();
    const auto active = downloadManager_.GetActiveSafeIds();
    for (const auto& id : ids) {
        if (!seen.insert(id).second) continue;
        const auto* item = FindLibraryItem(id);
        std::string reason;
        if (!item) reason = "该壁纸已移出或不存在";
        else if (std::any_of(active.begin(), active.end(), [&](const auto& name) {
            return _stricmp(name.c_str(), SanitizeId(id).c_str()) == 0;
        })) reason = "正在下载或安装，请先取消或等待完成";
        else if (permanent) {
            const bool original = item->source == "local" && item->type == "video";
            if (confirmed.contains(id) && (!original || confirmed.at(id) != item->localPath))
                reason = "确认的原视频路径与当前记录不一致";
            else if (!original || confirmed.contains(id)) {
                RemovalFiles plan;
                reason = PlanFileRemoval(*item, library_, plan);
                if (reason.empty()) files.emplace(id, std::move(plan));
            }
        }
        if (!reason.empty()) {
            failures.push_back({{"id", id}, {"reason", reason}});
            continue;
        }
        removed.insert(id);
        tasks.insert(id);
        if (item->source == "store" && !item->storeId.empty()) tasks.insert(item->storeId);
    }

    if (!removed.empty()) {
        auto next = library_;
        auto settings = settings_;
        auto scheduler = playlistScheduler_;
        std::erase_if(next, [&](const auto& item) { return removed.contains(item.id); });
        std::erase_if(settings.lastAppliedByMonitor, [&](const auto& entry) { return removed.contains(entry.second); });
        std::erase_if(settings.recentWallpaperIds, [&](const auto& id) { return removed.contains(id); });
        for (const auto& id : removed) scheduler.RemoveWallpaperFromAll(id);

        // Commit the index last. No renderer or file is touched if any write fails.
        const bool wroteSettings = storage_.SaveSettings(settings);
        const bool wroteLists = wroteSettings && storage_.SavePlaylists(scheduler.GetPlaylists());
        if (!wroteLists || !storage_.SaveWallpaperLibrary(next)) {
            bool restored = true;
            if (wroteLists) restored = storage_.SavePlaylists(playlistScheduler_.GetPlaylists());
            if (wroteSettings && !storage_.SaveSettings(settings_)) restored = false;
            error = restored ? "移除未保存，已保留壁纸及文件，请检查磁盘空间和权限" :
                               "移除未保存，壁纸文件已保留，部分播放设置未能恢复，请检查磁盘权限";
            return nullptr;
        }
        library_ = std::move(next);
        settings_ = std::move(settings);
        playlistScheduler_ = std::move(scheduler);
        downloadManager_.ForgetFinished(tasks);

        std::set<std::string> pending, playing;
        for (const auto& [monitor, session] : pending_)
            if (removed.contains(session.wallpaperId)) pending.insert(monitor);
        for (const auto& monitor : pending) CancelPending(monitor);
        for (const auto& [monitor, session] : sessions_)
            if (removed.contains(session.wallpaperId)) playing.insert(monitor);
        bool hadStatic = false;
        for (const auto& [monitor, id] : staticActiveByMonitor_) {
            if (!removed.contains(id)) continue;
            hadStatic = true;
            RestoreStaticBackground(monitor);
            if (settings_.staticBackups.contains(monitor)) {
                files.erase(id);
                warnings.push_back({{"id", id}, {"reason", "未能恢复系统背景，已保留图片文件"}});
            }
            playing.insert(monitor);
        }
        for (const auto& monitor : playing) StopMonitorSession(monitor, false);
        if (!playing.empty()) desktopHost_.RefreshDesktop();
        if (hadStatic && !storage_.SaveSettings(settings_))
            warnings.push_back({{"id", ""}, {"reason", "系统背景恢复记录未保存，请检查磁盘权限"}});
        for (const auto& [id, plan] : files) {
            if (!plan.erase()) warnings.push_back({{"id", id}, {"reason", "已移出，文件被占用或发生变化，部分文件未能删除，请手动检查。"}});
        }
        EmitLibraryChanged();
        EmitStateChanged();
        EmitEvent("downloadTasksChanged", {{"tasks", BuildDownloadTasksJson()}});
    }
    return {{"removedIds", removed}, {"failures", failures}, {"warnings", warnings},
            {"library", BuildLibraryJson()}, {"monitors", BuildMonitorsJson()},
            {"recentWallpaperIds", settings_.recentWallpaperIds}, {"playlists", BuildPlaylistsJson()},
            {"appInfo", BuildAppInfo().ToJson()}, {"tasks", BuildDownloadTasksJson()}};
}
}
