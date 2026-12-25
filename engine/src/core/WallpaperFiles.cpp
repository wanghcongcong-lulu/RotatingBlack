#include "core/WallpaperFiles.h"
#include "utils/StringUtil.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <memory>
#include <fstream>
#include <set>
#pragma comment(lib, "mfreadwrite.lib")

namespace wcc {
namespace fs = std::filesystem;
namespace {
using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
Handle Open(const fs::path& path, bool deleting = false) {
    auto h = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES | (deleting ? DELETE : 0),
        FILE_SHARE_READ | (deleting ? 0 : FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr,
        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    return Handle(h == INVALID_HANDLE_VALUE ? nullptr : h, &CloseHandle);
}
bool PlainPath(const fs::path& path) {
    if (!path.is_absolute() || path.root_name().native().size() != 2 || path != path.lexically_normal() ||
        path.relative_path().native().find_first_of(L":") != std::wstring::npos ||
        path.native().find(L'\0') != std::wstring::npos) return false;
    for (auto p = path; p != p.root_path(); p = p.parent_path()) {
        const auto attrs = GetFileAttributesW(p.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || attrs & FILE_ATTRIBUTE_REPARSE_POINT) return false;
    }
    return true;
}
std::string Identity(HANDLE h) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!h || !GetFileInformationByHandle(h, &info) || info.nNumberOfLinks != 1 ||
        info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE))
        return {};
    std::string key;
    for (auto n : {info.dwVolumeSerialNumber, info.nFileIndexHigh, info.nFileIndexLow,
                   info.ftCreationTime.dwHighDateTime, info.ftCreationTime.dwLowDateTime,
                   info.ftLastWriteTime.dwHighDateTime, info.ftLastWriteTime.dwLowDateTime,
                   info.nFileSizeHigh, info.nFileSizeLow}) key += std::to_string(n) + "-";
    return key;
}
bool IsVideo(const fs::path& path) {
    static const std::set<std::string> extensions{".mp4",".mov",".mkv",".webm",".avi",".m4v",".wmv"};
    if (!extensions.contains(ToLowerAscii(WideToUtf8(path.extension().wstring())))) return false;
    Microsoft::WRL::ComPtr<IMFSourceReader> reader;
    Microsoft::WRL::ComPtr<IMFMediaType> type;
    GUID major{};
    return SUCCEEDED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader)) &&
           SUCCEEDED(reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &type)) &&
           SUCCEEDED(type->GetGUID(MF_MT_MAJOR_TYPE, &major)) && major == MFMediaType_Video;
}
bool Inside(const fs::path& child, const fs::path& parent) {
    auto a = child.begin();
    for (const auto& part : parent) {
        if (a == child.end() || _wcsicmp(a->c_str(), part.c_str()) != 0) return false;
        ++a;
    }
    return true;
}
}

std::string WallpaperFileIdentity(const fs::path& path) {
    return PlainPath(path) ? Identity(Open(path).get()) : "";
}

bool RecordWebFiles(WallpaperItem& item, const fs::path& web) {
    if (!PlainPath(web)) return false;
    item.webFiles.clear();
    std::error_code ec;
    for (fs::recursive_directory_iterator it(web, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& path = it->path();
        if (!PlainPath(path)) return false;
        if (it->is_directory(ec)) continue;
        auto key = WallpaperFileIdentity(path);
        if (key.empty()) return false;
        item.webFiles.emplace(WideToUtf8(path.lexically_relative(web).wstring()), key);
    }
    return !ec && !item.webFiles.empty();
}

// Older releases kept no file IDs. Only adopt pre-existing managed copies when
// the library record, package layout and on-disk metadata still agree.
bool AdoptManagedCopy(WallpaperItem& item) {
    if (!item.fileIdentity.empty() || !item.webFiles.empty() || !item.installFiles.empty() ||
        item.id.empty() || SanitizeId(item.id) != item.id || item.fileSize <= 0) return false;
    const bool store = item.source == "store";
    if (!store && (item.source != "local" || item.type == "video" ||
        !(item.id.starts_with("local-") || item.id.starts_with("scene-")))) return false;
    const auto root = GetWallpapersDir() / Utf8ToWide(item.id);
    const fs::path path = Utf8ToWide(item.localPath);
    if (!PlainPath(path) || !Inside(path, root)) return false;
    std::error_code ec;
    WallpaperItem candidate = item;
    if (store) {
        const auto manifest = root / L"manifest.json";
        const auto key = WallpaperFileIdentity(manifest);
        if (key.empty() || fs::file_size(manifest, ec) > 65536 || ec) return false;
        std::ifstream input(manifest, std::ios::binary);
        const auto meta = json::parse(input, nullptr, false);
        if (!meta.is_object() || !meta.contains("id") || meta["id"] != item.id ||
            !meta.contains("sha256") || meta["sha256"] != item.sha256 || item.sha256.empty() ||
            !meta.contains("downloadedAt") || meta["downloadedAt"] != item.createdAt) return false;
        candidate.installFiles["manifest.json"] = key;
        const fs::path thumb = Utf8ToWide(item.thumbnailPath);
        if (!thumb.empty() && thumb != path && thumb.parent_path() == root &&
            (thumb.stem() == L"thumb" || thumb.stem() == L"cover")) {
            candidate.installFiles[WideToUtf8(thumb.filename().wstring())] = WallpaperFileIdentity(thumb);
        }
    }
    if (item.type == "web") {
        const auto web = root / L"web";
        if (!Inside(path, web) || !RecordWebFiles(candidate, web) ||
            !candidate.webFiles.contains(WideToUtf8((path / Utf8ToWide(item.entryFile)).lexically_relative(web).wstring())))
            return false;
        if (!store) {
            uintmax_t total = 0;
            for (const auto& [name, _] : candidate.webFiles) {
                total += fs::file_size(web / Utf8ToWide(name), ec);
                if (ec) return false;
            }
            if (total != static_cast<uintmax_t>(item.fileSize)) return false;
        }
    } else {
        if (path.parent_path() != root || path.filename() != Utf8ToWide(item.entryFile) ||
            fs::file_size(path, ec) != static_cast<uintmax_t>(item.fileSize) || ec) return false;
        candidate.fileIdentity = WallpaperFileIdentity(path);
        if (candidate.fileIdentity.empty()) return false;
        if (store) {
            std::string hash, error;
            if (!ComputeFileSha256Hex(path, hash, error) || hash != item.sha256) return false;
        }
    }
    item = std::move(candidate);
    return true;
}

std::string PlanFileRemoval(const WallpaperItem& item, const std::vector<WallpaperItem>& library, RemovalFiles& plan) {
    const fs::path path = Utf8ToWide(item.localPath);
    const auto root = GetWallpapersDir() / Utf8ToWide(SanitizeId(item.id));
    const bool external = item.type == "video" && item.source == "local";
    const std::string changed = "文件已变化、丢失、存在链接或无法核验身份。请仅移出并手动检查文件。";
    if (item.id.empty() || SanitizeId(item.id) != item.id || !PlainPath(path) || (item.source != "local" && item.source != "store")) return changed;
    if (external) {
        if (!item.id.starts_with("local-") || Inside(path, GetWallpapersDir()) ||
            item.fileIdentity.empty() || WallpaperFileIdentity(path) != item.fileIdentity || !IsVideo(path))
            return "无法确认这是导入时的原视频，请仅移出。旧版视频需要重新导入后才能彻底删除。";
        plan.files[path] = item.fileIdentity;
    } else {
        if (!PlainPath(root) || !Inside(path, root)) return changed;
        if (item.type == "web") {
            auto web = root / L"web";
            WallpaperItem live;
            if (!Inside(path, web) || !RecordWebFiles(live, web) || live.webFiles != item.webFiles) return changed;
            for (const auto& [name, key] : live.webFiles) plan.files[web / Utf8ToWide(name)] = key;
        } else {
            if ((item.type != "image" && item.type != "video") || path.parent_path() != root ||
                item.fileIdentity.empty() || WallpaperFileIdentity(path) != item.fileIdentity) return changed;
            plan.files[path] = item.fileIdentity;
        }
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            const auto& file = it->path();
            if (!PlainPath(file)) return changed;
            if (it->is_directory(ec)) {
                plan.directories.push_back(file);
            } else if (!plan.files.contains(file)) {
                const auto key = WallpaperFileIdentity(file);
                const auto name = WideToUtf8(file.filename().wstring());
                if (file.parent_path() != root || item.source != "store" || key.empty() ||
                    !item.installFiles.contains(name) || item.installFiles.at(name) != key) return changed;
                plan.files[file] = key;
            }
        }
        if (ec) return changed;
        std::reverse(plan.directories.begin(), plan.directories.end());
    }
    if (PlainPath(root)) plan.directories.push_back(root);
    for (const auto& other : library) {
        if (other.id == item.id) continue;
        const fs::path target = Utf8ToWide(other.localPath);
        if ((!external && Inside(target, root)) || (!target.empty() && Inside(path, target)) ||
            (!other.fileIdentity.empty() && other.fileIdentity == item.fileIdentity) ||
            (!external && _stricmp(SanitizeId(other.id).c_str(), SanitizeId(item.id).c_str()) == 0))
            return "其他壁纸也在使用该文件，请先仅移出重复引用。";
        if (!target.empty()) {
            std::error_code ec;
            if (fs::equivalent(target, path, ec)) return "文件被其他壁纸引用，已保留。";
        }
    }
    return {};
}

bool RemovalFiles::erase() const {
    // Acquire every file before deleting anything. Use the verified handle throughout.
    std::vector<Handle> handles;
    for (const auto& [path, key] : files) {
        auto file = Open(path, true);
        if (!file || !PlainPath(path) || key.empty() || Identity(file.get()) != key) return false;
        handles.push_back(std::move(file));
    }
    FILE_DISPOSITION_INFO disposition{TRUE};
    for (auto& file : handles) {
        if (!SetFileInformationByHandle(file.get(), FileDispositionInfo, &disposition, sizeof(disposition))) return false;
    }
    handles.clear();
    for (const auto& dir : directories) {
        // Never recurse into untracked files, even if the directory changed after validation.
        if (!PlainPath(dir) || !RemoveDirectoryW(dir.c_str())) return false;
    }
    return true;
}
}
