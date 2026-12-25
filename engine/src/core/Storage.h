#pragma once

#include "core/Types.h"
#include <filesystem>
#include <map>
#include <optional>
#include <vector>

namespace wcc {

class Storage {
public:
    Storage();

    // Settings
    AppSettings LoadSettings() const;
    bool SaveSettings(const AppSettings& settings) const;

    // Library
    std::vector<WallpaperItem> LoadWallpaperLibrary() const;
    bool SaveWallpaperLibrary(const std::vector<WallpaperItem>& items) const;

    // Playlists
    std::map<std::string, PlaylistConfig> LoadPlaylists() const;
    bool SavePlaylists(const std::map<std::string, PlaylistConfig>& playlists) const;

    std::filesystem::path DataDir() const { return dataDir_; }

private:
    bool WriteJsonAtomic(const std::filesystem::path& target, const json& data) const;
    std::optional<json> ReadJsonFile(const std::filesystem::path& target) const;

    std::filesystem::path dataDir_;
};

} // namespace wcc
