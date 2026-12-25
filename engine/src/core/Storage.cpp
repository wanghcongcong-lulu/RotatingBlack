#include "core/Storage.h"
#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <fstream>
#include <set>

namespace wcc {

Storage::Storage() : dataDir_(GetAppDataDir()) {
    std::error_code ec;
    std::filesystem::create_directories(dataDir_, ec);
    std::filesystem::create_directories(GetWallpapersDir(), ec);
}

bool Storage::WriteJsonAtomic(const std::filesystem::path& target, const json& data) const {
    try {
        auto tmp = target;
        tmp += L".tmp";
        {
            std::ofstream ofs(tmp, std::ios::out | std::ios::binary | std::ios::trunc);
            if (!ofs.is_open()) {
                Logger::Error("Failed to open temp file for writing: " + WideToUtf8(tmp.wstring()));
                return false;
            }
            std::string serialized = data.dump(2);
            ofs.write(serialized.data(), static_cast<std::streamsize>(serialized.size()));
            ofs.close();
            if (!ofs.good()) {
                std::error_code ignored;
                std::filesystem::remove(tmp, ignored);
                return false;
            }
        }
        std::error_code ec;
        std::filesystem::rename(tmp, target, ec);
        if (ec) {
            Logger::Error("Failed to replace settings file: " + ec.message());
            std::filesystem::remove(tmp, ec);
            return false;
        }
        return true;
    } catch (const std::exception& ex) {
        Logger::Error(std::string("WriteJsonAtomic exception: ") + ex.what());
        return false;
    }
}

std::optional<json> Storage::ReadJsonFile(const std::filesystem::path& target) const {
    std::error_code ec;
    if (!std::filesystem::exists(target, ec)) return std::nullopt;
    std::ifstream input(target, std::ios::binary);
    if (!input) throw std::runtime_error("无法读取本地数据，请检查文件权限或占用情况");
    auto data = json::parse(input, nullptr, false);
    if (input.bad()) throw std::runtime_error("读取本地数据失败，请检查磁盘");
    if (target.filename() == L"library.json" ? data.is_array() : data.is_object()) return data;
    input.close();
    // Preserve the original bytes before a later save can replace a damaged document.
    const auto backup = target.wstring() + L".invalid-" + Utf8ToWide(GenerateId("backup"));
    if (!std::filesystem::copy_file(target, backup, ec)) {
        throw std::runtime_error("无法备份损坏的本地数据，已停止写入");
    }
    Logger::Warn("Invalid JSON backed up: " + WideToUtf8(backup));
    return std::nullopt;
}

AppSettings Storage::LoadSettings() const {
    auto opt = ReadJsonFile(dataDir_ / L"settings.json");
    if (opt && opt->is_object()) {
        auto settings = AppSettings::FromJson(*opt);
        if (!opt->contains("recentWallpaperIds")) {
            for (const auto& [_, id] : settings.lastAppliedByMonitor) {
                auto& recent = settings.recentWallpaperIds;
                if (!id.empty() && recent.size() < 50 && std::find(recent.begin(), recent.end(), id) == recent.end())
                    recent.push_back(id);
            }
        }
        return settings;
    }
    AppSettings defaults;
    // Detect first use before the engine persists its anonymous client ID.
    // A damaged or partial older profile should not be treated as a new user.
    for (const auto* file : {L"settings.json", L"library.json", L"playlists.json"}) {
        std::error_code ec;
        if (std::filesystem::exists(dataDir_ / file, ec) || ec) return defaults;
    }
    defaults.onboardingComplete = false;
    return defaults;
}

bool Storage::SaveSettings(const AppSettings& settings) const {
    return WriteJsonAtomic(dataDir_ / L"settings.json", settings.ToStorageJson());
}

std::vector<WallpaperItem> Storage::LoadWallpaperLibrary() const {
    std::vector<WallpaperItem> items;
    auto opt = ReadJsonFile(dataDir_ / L"library.json");
    if (!opt || !opt->is_array()) return items;
    std::set<std::string> seen;
    for (const auto& entry : *opt) {
        if (!entry.is_object()) continue;
        WallpaperItem item;
        try { item = WallpaperItem::FromJson(entry); }
        catch (const json::exception&) { Logger::Warn("Skipped invalid library entry"); continue; }
        if (item.id.empty() || !seen.insert(item.id).second) continue;
        // Refresh data URL for local thumbnail if file exists inside app data
        if (!item.thumbnailPath.empty()) {
            std::filesystem::path tp = Utf8ToWide(item.thumbnailPath);
            std::error_code ec;
            if (std::filesystem::exists(tp, ec)) {
                auto mapped = LocalPathToDataUrl(tp);
                if (!mapped.empty()) item.thumbnailUrl = mapped;
            }
        }
        items.push_back(std::move(item));
    }
    return items;
}

bool Storage::SaveWallpaperLibrary(const std::vector<WallpaperItem>& items) const {
    json arr = json::array();
    for (const auto& item : items) {
        arr.push_back(item.ToStorageJson());
    }
    return WriteJsonAtomic(dataDir_ / L"library.json", arr);
}

std::map<std::string, PlaylistConfig> Storage::LoadPlaylists() const {
    std::map<std::string, PlaylistConfig> result;
    auto opt = ReadJsonFile(dataDir_ / L"playlists.json");
    if (!opt || !opt->is_object()) return result;
    for (const auto& [k, v] : opt->items()) {
        if (!v.is_object()) continue;
        PlaylistConfig cfg;
        try { cfg = PlaylistConfig::FromJson(v); }
        catch (const json::exception&) { Logger::Warn("Skipped invalid playlist"); continue; }
        if (cfg.monitorId.empty()) cfg.monitorId = k;
        result[cfg.monitorId] = std::move(cfg);
    }
    return result;
}

bool Storage::SavePlaylists(const std::map<std::string, PlaylistConfig>& playlists) const {
    json obj = json::object();
    for (const auto& [k, cfg] : playlists) {
        obj[k] = cfg.ToJson();
    }
    return WriteJsonAtomic(dataDir_ / L"playlists.json", obj);
}

} // namespace wcc
