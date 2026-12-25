#pragma once

#include "core/Types.h"
#include <chrono>
#include <set>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace wcc {

class PlaylistScheduler {
public:
    PlaylistScheduler();

    void SetPlaylists(const std::map<std::string, PlaylistConfig>& playlists);
    void UpdatePlaylist(const PlaylistConfig& cfg);
    const std::map<std::string, PlaylistConfig>& GetPlaylists() const { return playlists_; }

    // Called periodically (e.g. every second); returns list of (monitorId, nextWallpaperId) due now
    using Clock = std::chrono::steady_clock;
    std::vector<std::pair<std::string, std::string>> Tick(const std::set<std::string>& paused,
                                                          Clock::time_point now = Clock::now());

    // Immediately advances playlist for monitorId and returns next wallpaperId
    std::optional<std::string> Advance(const std::string& monitorId);

    // Removes a deleted wallpaper ID from all playlists
    void RemoveWallpaperFromAll(const std::string& wallpaperId);

private:
    std::optional<std::string> PickNext(PlaylistConfig& cfg, Clock::time_point now);

    std::map<std::string, PlaylistConfig> playlists_;
    std::map<std::string, std::chrono::steady_clock::time_point> lastSwitchTime_;
};

} // namespace wcc
