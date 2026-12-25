#include "system/CacheManager.h"
#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <windows.h>
#include <filesystem>
#include <stdexcept>

namespace wcc {

int64_t CacheManager::ComputeDirectorySize(const std::filesystem::path& dir) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) return 0;
    int64_t total = 0;
    std::filesystem::recursive_directory_iterator it(dir, std::filesystem::directory_options::skip_permission_denied, ec);
    for (; !ec && it != std::filesystem::recursive_directory_iterator{}; it.increment(ec)) {
        std::error_code statError;
        if (it->is_regular_file(statError)) {
            auto sz = it->file_size(statError);
            if (!statError) total += static_cast<int64_t>(sz);
        }
    }
    return total;
}

int64_t CacheManager::QueryFreeDiskBytes(const std::filesystem::path& dir) {
    ULARGE_INTEGER freeAvail{};
    ULARGE_INTEGER totalBytes{};
    ULARGE_INTEGER totalFree{};
    std::wstring pathW = dir.wstring();
    if (GetDiskFreeSpaceExW(pathW.c_str(), &freeAvail, &totalBytes, &totalFree)) {
        return static_cast<int64_t>(freeAvail.QuadPart);
    }
    return 0;
}

CacheStats CacheManager::GetStats(const std::string& clientId, int wallpapersCount) const {
    CacheStats stats;
    auto appData = GetAppDataDir();
    auto wallpapersDir = GetWallpapersDir();
    auto downloadsDir = GetDownloadsCacheDir();
    auto thumbsDir = GetThumbnailsCacheDir();

    stats.dataDir = WideToUtf8(appData.wstring());
    stats.wallpapersCount = wallpapersCount;
    stats.wallpapersBytes = ComputeDirectorySize(wallpapersDir);
    stats.tempDownloadsBytes = ComputeDirectorySize(downloadsDir);
    stats.thumbnailsBytes = ComputeDirectorySize(thumbsDir);
    stats.totalBytes = stats.wallpapersBytes + stats.tempDownloadsBytes + stats.thumbnailsBytes;
    stats.freeDiskBytes = QueryFreeDiskBytes(appData);
    stats.clientId = clientId;
    return stats;
}

CacheStats CacheManager::ClearCache(const std::string& scope,
                                    const std::set<std::string>& activeSafeIds,
                                    const std::string& clientId,
                                    int wallpapersCount) const {
    std::error_code ec;
    bool clearTemp = (scope == "temp" || scope == "all_cache");
    bool clearThumbs = (scope == "thumbnails" || scope == "all_cache");

    bool failed = false;
    std::set<std::string> active;
    for (const auto& id : activeSafeIds) active.insert(ToLowerAscii(id));
    auto clearFiles = [&](const auto& dir, bool downloads) {
        std::filesystem::directory_iterator it(dir, ec);
        for (; !ec && it != std::filesystem::directory_iterator{}; it.increment(ec)) {
            std::error_code fileError;
            if (!it->is_regular_file(fileError)) continue;
            const auto name = ToLowerAscii(WideToUtf8(it->path().filename().wstring()));
            if (downloads && !name.ends_with(".part") && !name.ends_with(".meta.json")) continue;
            if (active.contains(name.substr(0, name.find('.')))) continue;
            std::filesystem::remove(it->path(), fileError);
            if (fileError) failed = true;
        }
        if (ec) failed = true;
    };
    if (clearTemp) clearFiles(GetDownloadsCacheDir(), true);
    if (clearThumbs) clearFiles(GetThumbnailsCacheDir(), false);
    if (failed) throw std::runtime_error("部分缓存未能清理，请检查文件占用和权限");
    return GetStats(clientId, wallpapersCount);
}

} // namespace wcc
