#pragma once
#include "core/Types.h"
#include <filesystem>
namespace wcc {
std::string WallpaperFileIdentity(const std::filesystem::path& path);
bool RecordWebFiles(WallpaperItem& item, const std::filesystem::path& web);
bool AdoptManagedCopy(WallpaperItem& item);
struct RemovalFiles {
    std::map<std::filesystem::path, std::string> files;
    std::vector<std::filesystem::path> directories;
    bool erase() const;
};
std::string PlanFileRemoval(const WallpaperItem& item, const std::vector<WallpaperItem>& library, RemovalFiles& plan);
}
