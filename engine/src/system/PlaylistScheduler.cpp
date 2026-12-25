#include "system/PlaylistScheduler.h"

#include <algorithm>
#include <random>

namespace wcc {

PlaylistScheduler::PlaylistScheduler() = default;

void PlaylistScheduler::SetPlaylists(const std::map<std::string, PlaylistConfig>& playlists) {
    playlists_ = playlists;
    lastSwitchTime_.clear();
    auto now = std::chrono::steady_clock::now();
    for (const auto& [monId, _] : playlists_) {
        if (lastSwitchTime_.find(monId) == lastSwitchTime_.end()) {
            lastSwitchTime_[monId] = now;
        }
    }
}

void PlaylistScheduler::UpdatePlaylist(const PlaylistConfig& cfg) {
    playlists_[cfg.monitorId] = cfg;
    lastSwitchTime_[cfg.monitorId] = std::chrono::steady_clock::now();
}

std::optional<std::string> PlaylistScheduler::PickNext(PlaylistConfig& cfg, Clock::time_point now) {
    if (cfg.wallpaperIds.empty()) return std::nullopt;
    if (cfg.wallpaperIds.size() == 1) {
        lastSwitchTime_[cfg.monitorId] = now;
        cfg.currentIndex = 0;
        return cfg.wallpaperIds[0];
    }

    int nextIdx = 0;
    if (cfg.shuffle) {
        static thread_local std::mt19937 rng{std::random_device{}()};
        std::uniform_int_distribution<int> dist(0, static_cast<int>(cfg.wallpaperIds.size()) - 1);
        nextIdx = dist(rng);
        if (nextIdx == cfg.currentIndex) {
            nextIdx = (nextIdx + 1) % static_cast<int>(cfg.wallpaperIds.size());
        }
    } else {
        nextIdx = (std::max(0, cfg.currentIndex) % static_cast<int>(cfg.wallpaperIds.size()) + 1) % static_cast<int>(cfg.wallpaperIds.size());
    }

    cfg.currentIndex = nextIdx;
    lastSwitchTime_[cfg.monitorId] = now;
    return cfg.wallpaperIds[static_cast<size_t>(nextIdx)];
}

std::vector<std::pair<std::string, std::string>> PlaylistScheduler::Tick(const std::set<std::string>& paused, Clock::time_point now) {
    std::vector<std::pair<std::string, std::string>> due;
    for (auto& [monId, cfg] : playlists_) {
        if (paused.contains(monId) || !cfg.enabled || cfg.wallpaperIds.empty()) continue;
        auto it = lastSwitchTime_.find(monId);
        if (it == lastSwitchTime_.end()) {
            lastSwitchTime_[monId] = now;
            continue;
        }
        auto elapsedMin = std::chrono::duration_cast<std::chrono::seconds>(now - it->second).count();
        int64_t intervalSec = static_cast<int64_t>(std::max(1, cfg.intervalMinutes)) * 60;
        if (elapsedMin >= intervalSec) {
            if (auto wpId = PickNext(cfg, now)) {
                due.emplace_back(monId, *wpId);
            }
        }
    }
    return due;
}

std::optional<std::string> PlaylistScheduler::Advance(const std::string& monitorId) {
    auto it = playlists_.find(monitorId);
    if (it == playlists_.end()) return std::nullopt;
    return PickNext(it->second, Clock::now());
}

void PlaylistScheduler::RemoveWallpaperFromAll(const std::string& wallpaperId) {
    for (auto& [_, cfg] : playlists_) {
        auto& ids = cfg.wallpaperIds;
        const auto pos = std::min(ids.size(), static_cast<size_t>(std::max(0, cfg.currentIndex)));
        cfg.currentIndex = static_cast<int>(std::count_if(ids.begin(), ids.begin() + pos,
            [&](const auto& id) { return id != wallpaperId; }));
        ids.erase(std::remove(ids.begin(), ids.end(), wallpaperId), ids.end());
        if (ids.empty()) cfg.enabled = false;
        if (cfg.currentIndex >= static_cast<int>(ids.size())) {
            cfg.currentIndex = 0;
        }
    }
}

} // namespace wcc
