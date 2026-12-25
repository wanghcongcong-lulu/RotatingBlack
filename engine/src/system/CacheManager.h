#pragma once

#include "core/Types.h"
#include <set>
#include <string>

namespace wcc {

class CacheManager {
public:
    CacheManager() = default;

    CacheStats GetStats(const std::string& clientId, int wallpapersCount) const;

    // scope: "temp" | "thumbnails" | "all_cache"
    // activeSafeIds: sanitized IDs currently downloading/queued (never deleted!)
    CacheStats ClearCache(const std::string& scope,
                          const std::set<std::string>& activeSafeIds,
                          const std::string& clientId,
                          int wallpapersCount) const;

private:
    static int64_t ComputeDirectorySize(const std::filesystem::path& dir);
    static int64_t QueryFreeDiskBytes(const std::filesystem::path& dir);
};

} // namespace wcc
