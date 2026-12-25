#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>
#include <map>
#include <cstdint>
#include <algorithm>

namespace wcc {

using json = nlohmann::json;

enum class ScaleMode {
    Fill,
    Fit,
    Stretch
};

inline std::string ScaleModeToString(ScaleMode mode) {
    switch (mode) {
        case ScaleMode::Fill: return "fill";
        case ScaleMode::Fit: return "fit";
        case ScaleMode::Stretch: return "stretch";
    }
    return "fill";
}

inline ScaleMode ScaleModeFromString(const std::string& s) {
    if (s == "fit") return ScaleMode::Fit;
    if (s == "stretch") return ScaleMode::Stretch;
    return ScaleMode::Fill;
}

struct MonitorInfo {
    std::string id;
    std::string name;
    std::string deviceName;
    int x = 0;
    int y = 0;
    int width = 1920;
    int height = 1080;
    double dpiScale = 1.0;
    int refreshRate = 60;
    bool isPrimary = false;
    std::string activeWallpaperId; // empty -> serialized as null
    bool isPaused = false;

    json ToJson() const {
        return json{
            {"id", id},
            {"name", name},
            {"deviceName", deviceName},
            {"x", x},
            {"y", y},
            {"width", width},
            {"height", height},
            {"dpiScale", dpiScale},
            {"refreshRate", refreshRate},
            {"isPrimary", isPrimary},
            {"activeWallpaperId", activeWallpaperId.empty() ? json(nullptr) : json(activeWallpaperId)},
            {"isPaused", isPaused}
        };
    }
};

struct WallpaperItem {
    std::string id;
    std::string storeId;
    int version = 1;
    std::string sha256;
    std::string title;
    std::string description;
    std::string author;
    std::string type;       // "video" | "web" | "image"
    std::string category;
    std::vector<std::string> tags;
    std::string resolution;
    int64_t fileSize = 0;
    std::string localPath;     // file path (video/image) or directory path (web)
    std::string entryFile;     // e.g. "index.html" for web, filename for video/image
    std::string thumbnailPath; // local filesystem path to thumbnail
    std::string thumbnailUrl;  // https://data.wallpapercc.local/... or remote URL
    std::string source;        // "store" | "local"
    bool studio = false;
    bool audioReactive = false;
    bool favorite = false;
    std::string createdAt;
    // Native-only file identities. The UI never supplies a path to delete.
    std::string fileIdentity;
    std::map<std::string, std::string> webFiles, installFiles;

    json ToStorageJson() const {
        auto result = ToJson();
        if (!fileIdentity.empty()) result["fileIdentity"] = fileIdentity;
        if (!installFiles.empty()) result["installFiles"] = installFiles;
        if (!webFiles.empty()) result["webFiles"] = webFiles;
        return result;
    }

    json ToJson() const {
        return json{
            {"id", id},
            {"storeId", storeId.empty() ? id : storeId},
            {"version", version},
            {"sha256", sha256},
            {"title", title},
            {"description", description},
            {"author", author},
            {"type", type},
            {"category", category},
            {"tags", tags},
            {"resolution", resolution},
            {"fileSize", fileSize},
            {"localPath", localPath},
            {"entryFile", entryFile},
            {"thumbnailPath", thumbnailPath},
            {"thumbnailUrl", thumbnailUrl},
            {"source", source},
            {"studio", studio},
            {"audioReactive", audioReactive},
            {"favorite", favorite},
            {"createdAt", createdAt}
        };
    }

    static WallpaperItem FromJson(const json& j) {
        WallpaperItem w;
        w.id = j.value("id", "");
        w.storeId = j.value("storeId", w.id);
        w.version = std::max(1, j.value("version", 1));
        w.sha256 = j.value("sha256", "");
        w.title = j.value("title", "");
        w.description = j.value("description", "");
        w.author = j.value("author", "本地导入");
        w.type = j.value("type", "image");
        w.category = j.value("category", "abstract");
        if (j.contains("tags") && j["tags"].is_array()) {
            for (const auto& t : j["tags"]) {
                if (t.is_string()) w.tags.push_back(t.get<std::string>());
            }
        }
        w.resolution = j.value("resolution", "");
        w.fileSize = j.value("fileSize", int64_t{0});
        w.localPath = j.value("localPath", "");
        w.entryFile = j.value("entryFile", "");
        w.thumbnailPath = j.value("thumbnailPath", "");
        w.thumbnailUrl = j.value("thumbnailUrl", "");
        w.source = j.value("source", "local");
        w.studio = j.value("studio", false);
        w.audioReactive = j.value("audioReactive", false);
        w.favorite = j.value("favorite", false);
        w.createdAt = j.value("createdAt", "");
        if (j.contains("fileIdentity") && j["fileIdentity"].is_string()) w.fileIdentity = j["fileIdentity"];
        if (j.contains("installFiles") && j["installFiles"].is_object())
            w.installFiles = j["installFiles"].get<std::map<std::string, std::string>>();
        if (j.contains("webFiles") && j["webFiles"].is_object()) {
            for (const auto& [name, id] : j["webFiles"].items()) {
                if (id.is_string()) w.webFiles.emplace(name, id.get<std::string>());
            }
        }
        return w;
    }
};

// Only used on disk. A previously saved original is reusable if Windows still
// reports the wallpaper installed by this application on the same monitor.
struct StaticWallpaperBackup {
    std::string original;
    std::string applied;
    std::string OriginalFor(const std::string& current) const {
        return !applied.empty() && applied == current ? original : current;
    }
};

struct AppSettings {
    int volume = 50; // 0..100
    bool muted = false;
    std::string scaleMode = "fill"; // "fill" | "fit" | "stretch"
    int fpsLimit = 60;
    bool perDisplayPause = false;
    bool pauseOnBattery = false;
    bool pauseOnFullscreen = true;
    bool pauseOnMaximized = false;
    bool autoStart = false;
    bool minimizeToTray = true;
    // Missing in pre-1.6.1 settings. Only Storage can identify a fresh profile.
    bool onboardingComplete = true;
    std::string theme = "dark"; // "dark" | "light"
    std::string storeMode = "cloud"; // "cloud" | "public" | "custom" | "local"
    std::string storeBaseUrl = "https://rotating-black-store.macdock-cc.workers.dev";

    // Internal persistence: stable anonymous client ID + last applied wallpaper per monitor
    std::string clientId;
    std::map<std::string, std::string> lastAppliedByMonitor;
    std::vector<std::string> recentWallpaperIds;
    std::map<std::string, StaticWallpaperBackup> staticBackups;

    json ToJson() const {
        return json{
            {"volume", volume},
            {"muted", muted},
            {"scaleMode", scaleMode},
            {"fpsLimit", fpsLimit},
            {"perDisplayPause", perDisplayPause},
            {"pauseOnBattery", pauseOnBattery},
            {"pauseOnFullscreen", pauseOnFullscreen},
            {"pauseOnMaximized", pauseOnMaximized},
            {"autoStart", autoStart},
            {"minimizeToTray", minimizeToTray},
            {"onboardingComplete", onboardingComplete},
            {"theme", theme},
            {"storeMode", storeMode},
            {"storeBaseUrl", storeBaseUrl}
        };
    }

    json ToStorageJson() const {
        json j = ToJson();
        j["clientId"] = clientId;
        j["lastAppliedByMonitor"] = lastAppliedByMonitor;
        j["recentWallpaperIds"] = recentWallpaperIds;
        j["staticBackups"] = json::object();
        for (const auto& [id, backup] : staticBackups) {
            j["staticBackups"][id] = {{"original", backup.original}, {"applied", backup.applied}};
        }
        return j;
    }

    static AppSettings FromJson(const json& input) {
        AppSettings s;
        // Ignore an incompatible field without losing the rest of the configuration.
        json j = s.ToStorageJson();
        for (auto& [key, value] : j.items()) {
            auto it = input.find(key);
            if (it != input.end() && (it->type() == value.type() ||
                (value.is_number_integer() && it->is_number_integer()))) value = *it;
        }
        if (j.contains("volume") && j["volume"].is_number()) {
            int v = j["volume"].get<int>();
            s.volume = v < 0 ? 0 : (v > 100 ? 100 : v);
        }
        s.muted = j.value("muted", false);
        s.scaleMode = j.value("scaleMode", "fill");
        if (s.scaleMode != "fill" && s.scaleMode != "fit" && s.scaleMode != "stretch") {
            s.scaleMode = "fill";
        }
        s.fpsLimit = std::clamp(j.value("fpsLimit", 60), 15, 120);
        s.perDisplayPause = j.value("perDisplayPause", false);
        s.pauseOnBattery = j.value("pauseOnBattery", false);
        s.pauseOnFullscreen = j.value("pauseOnFullscreen", true);
        s.pauseOnMaximized = j.value("pauseOnMaximized", false);
        s.autoStart = j.value("autoStart", false);
        s.minimizeToTray = j.value("minimizeToTray", true);
        s.onboardingComplete = j.value("onboardingComplete", true);
        s.theme = j.value("theme", "dark");
        if (s.theme != "dark" && s.theme != "light") s.theme = "dark";
        s.storeMode = j.value("storeMode", "cloud");
        if (s.storeMode != "cloud" && s.storeMode != "public" && s.storeMode != "custom" && s.storeMode != "local") {
            s.storeMode = "cloud";
        }
        s.storeBaseUrl = j.value("storeBaseUrl", "https://rotating-black-store.macdock-cc.workers.dev");
        // Smooth migration away from legacy localhost dev ports to official Cloudflare Workers store
        if (!input.contains("storeMode") && (s.storeBaseUrl == "http://127.0.0.1:8787" || s.storeBaseUrl == "http://127.0.0.1:8787/" ||
            s.storeBaseUrl == "http://localhost:8787" || s.storeBaseUrl == "http://localhost:8787/" ||
            s.storeBaseUrl == "http://127.0.0.1:18787" || s.storeBaseUrl == "http://127.0.0.1:18787/" ||
            s.storeBaseUrl == "http://localhost:18787" || s.storeBaseUrl == "http://localhost:18787/")) {
            s.storeBaseUrl = "https://rotating-black-store.macdock-cc.workers.dev";
            s.storeMode = "cloud";
        }
        s.clientId = j.value("clientId", "");
        if (j["recentWallpaperIds"].is_array()) {
            for (const auto& id : j["recentWallpaperIds"]) {
                if (!id.is_string() || id == "") continue;
                auto value = id.get<std::string>();
                if (std::find(s.recentWallpaperIds.begin(), s.recentWallpaperIds.end(), value) == s.recentWallpaperIds.end())
                    s.recentWallpaperIds.push_back(std::move(value));
                if (s.recentWallpaperIds.size() >= 50) break;
            }
        }
        if (j.contains("lastAppliedByMonitor") && j["lastAppliedByMonitor"].is_object()) {
            for (auto& [k, val] : j["lastAppliedByMonitor"].items()) {
                if (val.is_string()) s.lastAppliedByMonitor[k] = val.get<std::string>();
            }
        }
        for (const auto& [id, record] : j["staticBackups"].items()) {
            if (record.is_object() && record.contains("original") && record["original"].is_string() &&
                record.contains("applied") && record["applied"].is_string() && record["applied"] != "") {
                s.staticBackups[id] = {record["original"].get<std::string>(), record["applied"].get<std::string>()};
            }
        }
        return s;
    }
};

struct PlaylistConfig {
    std::string monitorId;
    bool enabled = false;
    int intervalMinutes = 15;
    bool shuffle = false;
    std::vector<std::string> wallpaperIds;
    int currentIndex = 0;

    json ToJson() const {
        return json{
            {"monitorId", monitorId},
            {"enabled", enabled},
            {"intervalMinutes", intervalMinutes},
            {"shuffle", shuffle},
            {"wallpaperIds", wallpaperIds},
            {"currentIndex", currentIndex}
        };
    }

    static PlaylistConfig FromJson(const json& j) {
        PlaylistConfig p;
        p.monitorId = j.value("monitorId", "");
        p.enabled = j.value("enabled", false);
        p.intervalMinutes = std::max(1, j.value("intervalMinutes", 15));
        p.shuffle = j.value("shuffle", false);
        if (j.contains("wallpaperIds") && j["wallpaperIds"].is_array()) {
            for (const auto& id : j["wallpaperIds"]) {
                if (id.is_string() && !id.get_ref<const std::string&>().empty()) p.wallpaperIds.push_back(id.get<std::string>());
            }
        }
        p.currentIndex = std::clamp(j.value("currentIndex", 0), 0,
                                    std::max(0, static_cast<int>(p.wallpaperIds.size()) - 1));
        return p;
    }
};

struct DownloadTask {
    std::string wallpaperId;
    std::string title;
    std::string type;
    std::string status = "queued"; // queued|downloading|verifying|extracting|applying|completed|failed|cancelled
    int64_t receivedBytes = 0;
    int64_t totalBytes = 0;
    int percent = 0;
    int64_t speedBytesPerSec = 0;
    int64_t etaSeconds = -1;
    std::string errorCode;
    std::string errorMessage;
    std::string autoApplyMonitorId;
    std::string startedAt;
    std::string updatedAt;

    json ToJson() const {
        return json{
            {"id", wallpaperId},
            {"wallpaperId", wallpaperId},
            {"title", title},
            {"type", type},
            {"status", status},
            {"stage", status},
            {"receivedBytes", receivedBytes},
            {"totalBytes", totalBytes},
            {"percent", percent},
            {"speedBytesPerSec", speedBytesPerSec},
            {"etaSeconds", etaSeconds},
            {"errorCode", errorCode},
            {"errorMessage", errorMessage},
            {"autoApplyMonitorId", autoApplyMonitorId},
            {"startedAt", startedAt},
            {"updatedAt", updatedAt}
        };
    }
};

struct CacheStats {
    std::string dataDir;
    int wallpapersCount = 0;
    int64_t wallpapersBytes = 0;
    int64_t tempDownloadsBytes = 0;
    int64_t thumbnailsBytes = 0;
    int64_t totalBytes = 0;
    int64_t freeDiskBytes = 0;
    std::string clientId;

    json ToJson() const {
        return json{
            {"dataDir", dataDir},
            {"wallpapersCount", wallpapersCount},
            {"wallpapersBytes", wallpapersBytes},
            {"tempDownloadsBytes", tempDownloadsBytes},
            {"thumbnailsBytes", thumbnailsBytes},
            {"totalBytes", totalBytes},
            {"freeDiskBytes", freeDiskBytes},
            {"clientId", clientId}
        };
    }
};

struct ActiveRendererInfo {
    std::string monitorId;
    std::string wallpaperId;
    std::string type;
    std::string renderer;
    std::string state;

    json ToJson() const {
        return json{
            {"monitorId", monitorId},
            {"wallpaperId", wallpaperId},
            {"type", type},
            {"renderer", renderer},
            {"state", state}
        };
    }
};

struct AppInfo {
    std::string version = WALLPAPERCC_VERSION;
    std::string osBuild;
    std::string desktopMode, installDir, dataNotice;
    std::string dataDir;
    int refreshRate = 60;
    std::vector<ActiveRendererInfo> activeRenderers;
    bool pausedAll = false;
    std::string autoPausedReason;

    json ToJson() const {
        json arr = json::array();
        for (const auto& r : activeRenderers) arr.push_back(r.ToJson());
        return json{
            {"version", version},
            {"osBuild", osBuild},
            {"desktopMode", desktopMode},
            {"installDir", installDir}, {"dataNotice", dataNotice},
            {"dataDir", dataDir},
            {"refreshRate", refreshRate},
            {"activeRenderers", arr},
            {"activeRendererCount", static_cast<int>(activeRenderers.size())},
            {"pausedAll", pausedAll},
            {"autoPausedReason", autoPausedReason}
        };
    }
};

} // namespace wcc
