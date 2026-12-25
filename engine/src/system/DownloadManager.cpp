#include "system/DownloadManager.h"
#include "core/WallpaperFiles.h"
#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <limits>

#include <array>
#include <future>
#include <utility>

namespace wcc {
#ifdef WCC_TESTING
std::string StoreTransportForTest(const std::string& url);
#endif
namespace {
// Each helper has an independent WinHTTP session. Never write out of order
// or use a speculative response unless the exact requested span was received.
struct TailRange {
    int64_t first = 0, last = 0;
    std::vector<char> data;
    std::future<bool> done;
    std::atomic<int64_t> completed{0};
    // Only the primary transfer thread consumes the future and reads data.
    bool validSpan = false;
    bool Ready() {
        if (done.valid() && done.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            validSpan = done.get();
        return validSpan;
    }
    bool Read(const std::wstring& host, INTERNET_PORT port, const std::wstring& path,
              DWORD flags, const std::string& client, int64_t total,
              const std::atomic<bool>& stop, const std::atomic<bool>& cancel) {
        using Handle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
        Handle session(WinHttpOpen(L"RotatingBlack/1.7.6", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0),WinHttpCloseHandle);
        if (!session) return false;
        WinHttpSetTimeouts(session.get(),3000,4000,4000,5000);
        Handle conn(WinHttpConnect(session.get(),host.c_str(),port,0),WinHttpCloseHandle);
        if (!conn) return false;
        Handle h(WinHttpOpenRequest(conn.get(),L"GET",path.c_str(),nullptr,WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES,flags),WinHttpCloseHandle);
        if (!h) return false;
        std::wstring span=std::to_wstring(first)+L"-"+std::to_wstring(last);
        std::wstring headers=L"Range: bytes="+span+L"\r\nAccept-Encoding: identity\r\n";
        if (!client.empty()) headers+=L"X-Client-Id: "+Utf8ToWide(client)+L"\r\n";
        if (stop || cancel || !WinHttpSendRequest(h.get(),headers.c_str(),static_cast<DWORD>(headers.size()),
               WINHTTP_NO_REQUEST_DATA,0,0,0) || !WinHttpReceiveResponse(h.get(),nullptr)) return false;
        DWORD code=0,size=sizeof(code);
        if (!WinHttpQueryHeaders(h.get(),WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,
                                 &code,&size,nullptr) || code!=206) return false;
        wchar_t cr[128]{};
        size=sizeof(cr);
        if (!WinHttpQueryHeaders(h.get(),WINHTTP_QUERY_CONTENT_RANGE,nullptr,cr,&size,nullptr) ||
            L"bytes "+span+L"/"+std::to_wstring(total)!=cr) return false;
        const size_t count=static_cast<size_t>(last-first+1);
        data.resize(count);
        size_t offset=0;
        while (!stop && !cancel && offset<count) {
            DWORD n=0;
            if (!WinHttpReadData(h.get(),data.data()+offset,static_cast<DWORD>(std::min<size_t>(65536,count-offset)),&n) || !n) return false;
            offset+=n;
            completed.store(static_cast<int64_t>(offset), std::memory_order_relaxed);
        }
        return offset==count;
    }
};
struct SlowLinkAssist {
    std::atomic<bool> stop{false};
    std::array<TailRange,2> parts;
    bool started=false;
    ~SlowLinkAssist() {
        stop=true;
        for (auto& p:parts) if (p.done.valid()) p.done.wait();
    }
    void Begin(std::wstring host,INTERNET_PORT port,std::wstring path,DWORD flags,std::string client,
               int64_t received,int64_t total,const std::shared_ptr<std::atomic<bool>>& cancel) {
        started=true;
        auto len=std::min<int64_t>((total-received)/3,16LL*1024*1024);
        int64_t pos=total-2*len;
        for (auto& p:parts) {
            p.first=pos;
            p.last=(pos+=len)-1;
            try {
                p.done=std::async(std::launch::async,[this,&p,host,port,path,flags,client,total,cancel] {
                    try {return p.Read(host,port,path,flags,client,total,stop,*cancel);}
                    catch (...) {return false;}
                });
            } catch (...) {stop=true;return;}
        }
    }
    int64_t Progress(int64_t received) const {
        if (!started || stop) return received;
        auto total=received;
        for (const auto& p:parts)
            total+=std::max<int64_t>(0,p.first+p.completed.load(std::memory_order_relaxed)-std::max(received,p.first));
        return total;
    }
    // Never abandon a live response unless the entire remaining suffix is ready.
    // On disconnect keep any complete, contiguous spans to reduce the next resume.
    void AppendAvailable(std::fstream& file, int64_t& received, bool disconnected) {
        if (!started || stop || received < parts.front().first) return;
        auto end = received;
        for (auto& p : parts) {
            if (end > p.last) continue;
            if (end < p.first || !p.Ready()) break;
            end = p.last + 1;
        }
        if (!disconnected && end != parts.back().last + 1) return;
        for (const auto& p : parts) {
            if (received >= end) break;
            if (received > p.last) continue;
            file.write(p.data.data() + (received - p.first), p.last + 1 - received);
            if (!file) break;
            received = p.last + 1;
        }
    }
};
} // namespace


DownloadManager::DownloadManager() = default;

DownloadManager::~DownloadManager() {
    Shutdown();
}

void DownloadManager::SetCallbacks(DownloadCallbacks callbacks) {
    std::lock_guard<std::mutex> lock(mutex_);
    callbacks_ = std::move(callbacks);
}

void DownloadManager::Shutdown() {
    shuttingDown_.store(true);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [_, flag] : activeCancelFlags_) {
            if (flag) flag->store(true);
        }
        for (const auto& job : pendingQueue_) {
            const auto& id = job.req.id;
            activeIds_.erase(id);
            activeCancelFlags_.erase(id);
            activePurgeFlags_.erase(id);
            UpdateTaskLocked(id, [](auto& task) {
                task.status = "cancelled";
                task.errorCode = "CANCELLED";
                task.errorMessage = "已退出程序，下载已取消";
                task.etaSeconds = -1;
            });
        }
        pendingQueue_.clear();
    }
    cv_.notify_all();

    std::vector<std::thread> toJoin;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        toJoin = std::move(workers_);
        workersStarted_ = false;
    }
    for (auto& t : toJoin) {
        if (t.joinable()) t.join();
    }
}

void DownloadManager::EnsureWorkersStartedLocked() {
    if (workersStarted_ || shuttingDown_.load()) return;
    workersStarted_ = true;
    for (size_t i = 0; i < kMaxWorkers; ++i) {
        workers_.emplace_back(&DownloadManager::WorkerLoop, this);
    }
}

bool DownloadManager::StartDownload(const DownloadRequest& req) {
    if (shuttingDown_.load() || req.id.empty()) return false;

    std::vector<DownloadTask> snapshot;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (shuttingDown_.load() || std::any_of(activeIds_.begin(), activeIds_.end(), [&](const auto& id) {
                return ToLowerAscii(SanitizeId(id)) == ToLowerAscii(SanitizeId(req.id));
            })) {
            Logger::Warn("DownloadManager: Task already queued/active for id=" + req.id);
            return false;
        }

        EnsureWorkersStartedLocked();
        activeIds_.insert(req.id);
        savedRequests_[req.id] = req;

        auto cancelFlag = std::make_shared<std::atomic<bool>>(false);
        auto purgeFlag = std::make_shared<std::atomic<bool>>(false);
        activeCancelFlags_[req.id] = cancelFlag;
        activePurgeFlags_[req.id] = purgeFlag;

        std::string now = CurrentIsoTimestamp();
        DownloadTask task;
        task.wallpaperId = req.id;
        task.title = req.title.empty() ? req.id : req.title;
        task.type = req.type;
        task.status = "queued";
        task.receivedBytes = 0;
        task.totalBytes = req.fileSize;
        task.percent = 0;
        task.speedBytesPerSec = 0;
        task.etaSeconds = -1;
        task.autoApplyMonitorId = req.autoApplyMonitorId;
        task.startedAt = now;
        task.updatedAt = now;

        tasks_[req.id] = task;
        taskOrder_.erase(std::remove(taskOrder_.begin(), taskOrder_.end(), req.id), taskOrder_.end());
        taskOrder_.insert(taskOrder_.begin(), req.id);

        pendingQueue_.push_back(QueuedJob{req, cancelFlag, purgeFlag});
        for (const auto& id : taskOrder_) {
            auto it = tasks_.find(id);
            if (it != tasks_.end()) snapshot.push_back(it->second);
        }
    }

    if (callbacks_.onTasksChanged) callbacks_.onTasksChanged(snapshot);
    cv_.notify_one();
    return true;
}

bool DownloadManager::CancelDownload(const std::string& wallpaperId, bool purgePart) {
    if (wallpaperId.empty()) return false;

    bool found = false;
    DownloadTask cancelledTask;
    bool removedFromQueue = false;
    std::vector<DownloadTask> snapshot;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto cfIt = activeCancelFlags_.find(wallpaperId);
        if (cfIt != activeCancelFlags_.end() && cfIt->second) {
            cfIt->second->store(true);
            found = true;
        }
        auto pfIt = activePurgeFlags_.find(wallpaperId);
        if (pfIt != activePurgeFlags_.end() && pfIt->second) {
            if (purgePart) pfIt->second->store(true);
        }

        // If still sitting in pendingQueue_, remove immediately and mark cancelled
        for (auto it = pendingQueue_.begin(); it != pendingQueue_.end(); ++it) {
            if (it->req.id == wallpaperId) {
                pendingQueue_.erase(it);
                activeIds_.erase(wallpaperId);
                activeCancelFlags_.erase(wallpaperId);
                activePurgeFlags_.erase(wallpaperId);
                removedFromQueue = true;
                found = true;
                break;
            }
        }

        auto tIt = tasks_.find(wallpaperId);
        if (tIt != tasks_.end() && removedFromQueue) {
            tIt->second.status = "cancelled";
            tIt->second.errorCode = "CANCELLED";
            tIt->second.errorMessage = "下载已取消";
            tIt->second.speedBytesPerSec = 0;
            tIt->second.etaSeconds = -1;
            tIt->second.updatedAt = CurrentIsoTimestamp();
            cancelledTask = tIt->second;
        }

        if (purgePart && removedFromQueue) {
            std::string safeId = SanitizeId(wallpaperId);
            auto partPath = GetDownloadsCacheDir() / Utf8ToWide(safeId + ".part");
            auto metaPath = GetDownloadsCacheDir() / Utf8ToWide(safeId + ".meta.json");
            RemovePartAndMeta(partPath, metaPath);
        }

        for (const auto& id : taskOrder_) {
            auto it = tasks_.find(id);
            if (it != tasks_.end()) snapshot.push_back(it->second);
        }
    }

    if (found) {
        Logger::Info("DownloadManager: Cancel requested for id=" + wallpaperId +
                     (purgePart ? " (purgePart=true)" : " (keeping .part for resume)"));
        if (!cancelledTask.wallpaperId.empty()) EmitProgress(cancelledTask);
        if (callbacks_.onTasksChanged) callbacks_.onTasksChanged(snapshot);
    }
    return found;
}

bool DownloadManager::RetryDownload(const std::string& wallpaperId) {
    DownloadRequest req;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = savedRequests_.find(wallpaperId);
        if (it == savedRequests_.end()) return false;
        req = it->second;
    }
    Logger::Info("DownloadManager: Retrying download (resumable) for id=" + wallpaperId);
    return StartDownload(req);
}

void DownloadManager::ForgetFinished(const std::set<std::string>& wallpaperIds) {
    std::lock_guard lock(mutex_);
    for (const auto& id : wallpaperIds) {
        if (activeIds_.contains(id)) continue;
        tasks_.erase(id);
        savedRequests_.erase(id);
        std::erase(taskOrder_, id);
    }
}

void DownloadManager::RecoverInterruptedInstalls(const std::vector<WallpaperItem>& library) {
    const auto root = GetWallpapersDir();
    std::error_code ec;
    std::filesystem::directory_iterator it(root, ec);
    for (; !ec && it != std::filesystem::directory_iterator{}; it.increment(ec)) {
        const auto name = WideToUtf8(it->path().filename().wstring());
        if (!name.starts_with(".previous-")) continue;
        const auto id = name.substr(10);
        if (id.empty() || SanitizeId(id) != id) continue;
        const auto live = root / Utf8ToWide(id);
        if (!std::filesystem::exists(live, ec) && !ec) {
            std::filesystem::rename(it->path(), live, ec);
            continue;
        }
        auto match = std::find_if(library.begin(), library.end(), [&](const auto& entry) {
            return entry.id == id && entry.source == "store";
        });
        if (match == library.end() || match->sha256.empty()) continue;
        auto matches = [&](const auto& folder) {
            std::ifstream file(folder / L"manifest.json", std::ios::binary);
            const auto doc = json::parse(file, nullptr, false);
            return doc.is_object() && doc.contains("sha256") && doc["sha256"] == match->sha256 &&
                   doc.contains("version") && doc["version"] == match->version;
        };
        if (matches(live)) {
            std::filesystem::remove_all(it->path(), ec);
        } else if (matches(it->path())) {
            const auto orphan = root / Utf8ToWide("." + GenerateId("recovery"));
            std::filesystem::rename(live, orphan, ec);
            if (!ec) std::filesystem::rename(it->path(), live, ec);
        }
    }
}

void DownloadManager::FinalizeInstall(const std::string& id, bool indexed) {
    const auto safe = SanitizeId(id);
    const auto live = GetWallpapersDir() / Utf8ToWide(safe);
    const auto previous = GetWallpapersDir() / Utf8ToWide(".previous-" + safe);
    std::error_code ec;
    if (indexed) {
        std::filesystem::remove_all(previous, ec);
        if (ec) Logger::Warn("Old wallpaper still in use; cleanup deferred.");
        RemovePartAndMeta(GetDownloadsCacheDir() / Utf8ToWide(safe + ".part"),
                          GetDownloadsCacheDir() / Utf8ToWide(safe + ".meta.json"));
    } else {
        const auto pending = GetWallpapersDir() / Utf8ToWide("." + GenerateId("unindexed"));
        std::filesystem::rename(live, pending, ec);
        if (!ec && std::filesystem::exists(previous, ec)) std::filesystem::rename(previous, live, ec);
        if (!ec) std::filesystem::remove_all(pending, ec);
        if (ec) Logger::Warn("Could not finish wallpaper rollback; recovery deferred.");
    }
    const std::string error = "文件已下载，但未能保存壁纸库，请检查磁盘权限后重试";
    {
        std::lock_guard lock(mutex_);
        activeIds_.erase(id);
        activeCancelFlags_.erase(id);
        activePurgeFlags_.erase(id);
        UpdateTaskLocked(id, [&](auto& task) {
            task.status = indexed ? "completed" : "failed";
            task.percent = indexed ? 100 : 99;
            task.errorCode = indexed ? "" : "INDEX_FAILED";
            task.errorMessage = indexed ? "" : error;
            task.speedBytesPerSec = 0;
            task.etaSeconds = indexed ? 0 : -1;
        });
    }
    EmitTasksSnapshot();
    if (!indexed && callbacks_.onError) callbacks_.onError(id, "INDEX_FAILED", error);
}

std::vector<DownloadTask> DownloadManager::GetTasks() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<DownloadTask> out;
    out.reserve(taskOrder_.size());
    for (const auto& id : taskOrder_) {
        auto it = tasks_.find(id);
        if (it != tasks_.end()) out.push_back(it->second);
    }
    return out;
}

std::set<std::string> DownloadManager::GetActiveSafeIds() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::set<std::string> safeIds;
    for (const auto& id : activeIds_) {
        safeIds.insert(SanitizeId(id));
    }
    return safeIds;
}

void DownloadManager::UpdateTaskLocked(const std::string& id, const std::function<void(DownloadTask&)>& mutator) {
    auto it = tasks_.find(id);
    if (it != tasks_.end()) {
        mutator(it->second);
        it->second.updatedAt = CurrentIsoTimestamp();
    }
}

void DownloadManager::EmitTasksSnapshot() {
    if (!callbacks_.onTasksChanged) return;
    callbacks_.onTasksChanged(GetTasks());
}

void DownloadManager::EmitProgress(const DownloadTask& task) {
    if (!callbacks_.onProgress) return;
    DownloadProgressEvent ev;
    ev.id = task.wallpaperId;
    ev.wallpaperId = task.wallpaperId;
    ev.stage = task.status;
    ev.status = task.status;
    ev.receivedBytes = task.receivedBytes;
    ev.totalBytes = task.totalBytes;
    ev.percent = task.percent;
    ev.speedBytesPerSec = task.speedBytesPerSec;
    ev.etaSeconds = task.etaSeconds;
    callbacks_.onProgress(ev);
}

void DownloadManager::WorkerLoop() {
    while (!shuttingDown_.load()) {
        QueuedJob job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [&]() { return shuttingDown_.load() || !pendingQueue_.empty(); });
            if (shuttingDown_.load()) break;
            job = std::move(pendingQueue_.front());
            pendingQueue_.pop_front();
        }
        try {
            ExecuteJob(job);
        } catch (const std::exception&) {
            const std::string message = "下载处理异常，请检查文件和磁盘后重试";
            {
                std::lock_guard lock(mutex_);
                activeIds_.erase(job.req.id);
                activeCancelFlags_.erase(job.req.id);
                activePurgeFlags_.erase(job.req.id);
                UpdateTaskLocked(job.req.id, [&](auto& task) {
                    task.status = "failed";
                    task.errorCode = "INSTALL_FAILED";
                    task.errorMessage = message;
                    task.speedBytesPerSec = 0;
                    task.etaSeconds = -1;
                });
            }
            EmitTasksSnapshot();
            if (callbacks_.onError) callbacks_.onError(job.req.id, "INSTALL_FAILED", message);
        }
    }
}

bool DownloadManager::ParseContentRangeTotal(const std::wstring& header, int64_t& outTotal) {
    // Expected format: "bytes start-end/total"
    std::string s = WideToUtf8(header);
    auto slash = s.find('/');
    if (slash == std::string::npos || slash + 1 >= s.size()) return false;
    std::string totalStr = Trim(s.substr(slash + 1));
    if (totalStr == "*") return false;
    try {
        int64_t val = std::stoll(totalStr);
        if (val > 0) {
            outTotal = val;
            return true;
        }
    } catch (...) {}
    return false;
}

void DownloadManager::RemovePartAndMeta(const std::filesystem::path& partPath, const std::filesystem::path& metaPath) {
    std::error_code ec;
    std::filesystem::remove(partPath, ec);
    std::filesystem::remove(metaPath, ec);
}

DownloadManager::FetchOutcome DownloadManager::DownloadResumableToPart(
    const DownloadRequest& req,
    const std::filesystem::path& partPath,
    const std::filesystem::path& metaPath,
    const std::shared_ptr<std::atomic<bool>>& cancelFlag,
    std::string& inOutExpectedSha256,
    int64_t& outFinalSize,
    std::string& outErrorCode,
    std::string& outErrorMessage
) {
    std::string fullUrl = ResolveUrl(req.storeBaseUrl, req.downloadUrl);
    const bool canSwitch = IsOfficialStore(req.storeBaseUrl) && req.downloadUrl == "/api/download/" + req.id &&
        req.fileSize > 0 && inOutExpectedSha256.size() == 64 &&
        inOutExpectedSha256.find_first_not_of("0123456789abcdef") == std::string::npos;
    const auto backupUrl = canSwitch ? ResolveUrl(BackupStore(req.storeBaseUrl), req.downloadUrl) : std::string{};
    std::error_code ec;
    std::filesystem::create_directories(partPath.parent_path(), ec);

    // A partial file is reusable only together with its matching metadata.
    if (std::filesystem::exists(partPath, ec)) {
        bool reusable = false;
        try {
            std::ifstream input(metaPath, std::ios::binary);
            auto meta = json::parse(input, nullptr, false);
            reusable = meta.is_object() && meta.value("wallpaperId", "") == req.id &&
                meta.value("version", 0) == req.version && (meta.value("downloadUrl", "") == fullUrl ||
                    (canSwitch && meta.value("downloadUrl", "") == backupUrl)) &&
                meta.value("totalBytes", int64_t{-1}) == req.fileSize &&
                ToLowerAscii(meta.value("sha256", "")) == inOutExpectedSha256;
        } catch (const json::exception&) {}
        if (!reusable) {
            RemovePartAndMeta(partPath, metaPath);
            if (std::filesystem::exists(partPath, ec) || ec) {
                outErrorCode = "CACHE_ERROR";
                outErrorMessage = "无法清理过期断点，请检查缓存文件是否被占用";
                return FetchOutcome::Error;
            }
        }
    }

    int64_t existingSize = 0;
    if (std::filesystem::exists(partPath, ec)) {
        auto sz = std::filesystem::file_size(partPath, ec);
        if (!ec) existingSize = static_cast<int64_t>(sz);
    }

    // Disk space pre-flight check: require max(fileSize * 2, 50MB)
    ULARGE_INTEGER freeAvail{}, totalDisk{}, totalFree{};
    std::wstring dataDirW = GetAppDataDir().wstring();
    if (GetDiskFreeSpaceExW(dataDirW.c_str(), &freeAvail, &totalDisk, &totalFree)) {
        const auto size = std::max(req.fileSize, existingSize);
        int64_t required = std::max<int64_t>(std::min(size, INT64_MAX / 2) * 2, 50LL * 1024 * 1024);
        if (static_cast<int64_t>(freeAvail.QuadPart) < required) {
            outErrorCode = "DISK_FULL";
            outErrorMessage = "磁盘剩余空间不足，请清理空间后重试";
            return FetchOutcome::Error;
        }
    }

    // Persist .meta.json for resume safety
    {
        json meta = {
            {"wallpaperId", req.id},
            {"version", req.version},
            {"sha256", inOutExpectedSha256},
            {"downloadUrl", fullUrl},
            {"totalBytes", req.fileSize},
            {"updatedAt", CurrentIsoTimestamp()}
        };
        std::ofstream mofs(metaPath, std::ios::out | std::ios::binary | std::ios::trunc);
        if (mofs.is_open()) {
            std::string s = meta.dump(2);
            mofs.write(s.data(), static_cast<std::streamsize>(s.size()));
            mofs.close();
        }
        if (!mofs) {
            outErrorCode = "CACHE_ERROR";
            outErrorMessage = "无法写入断点信息，请检查磁盘和目录权限";
            return FetchOutcome::Error;
        }
    }

    auto attemptTransfer = [&](int64_t resumeOffset, bool& needFullRetry) -> FetchOutcome {
        needFullRetry = false;
#ifdef WCC_TESTING
        std::wstring wurl = Utf8ToWide(StoreTransportForTest(fullUrl));
#else
        std::wstring wurl = Utf8ToWide(fullUrl);
#endif
        URL_COMPONENTSW uc{};
        uc.dwStructSize = sizeof(uc);
        wchar_t hostBuf[512]{};
        wchar_t pathBuf[2048]{};
        uc.lpszHostName = hostBuf;
        uc.dwHostNameLength = static_cast<DWORD>(std::size(hostBuf));
        uc.lpszUrlPath = pathBuf;
        uc.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));

        if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
            outErrorCode = "NETWORK_ERROR";
            outErrorMessage = "无效的下载地址，请刷新商店目录";
            return FetchOutcome::Error;
        }

        std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
        std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
        if (path.empty()) path = L"/";
        bool isHttps = (uc.nScheme == INTERNET_SCHEME_HTTPS);

        HINTERNET hSession = WinHttpOpen(
            L"RotatingBlack/1.7.6 (Windows NT 10.0; Win64; x64)",
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0
        );
        if (!hSession) {
            outErrorCode = "NETWORK_ERROR";
            outErrorMessage = "WinHttpOpen 失败";
            return FetchOutcome::Error;
        }
        WinHttpSetTimeouts(hSession, 5000, 8000, 8000, 10000);
        DWORD redirectPolicy = canSwitch ? WINHTTP_OPTION_REDIRECT_POLICY_NEVER : WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
        WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

        HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), uc.nPort, 0);
        if (!hConnect) {
            WinHttpCloseHandle(hSession);
            outErrorCode = "NETWORK_ERROR";
            outErrorMessage = "无法连接服务器: " + WideToUtf8(host);
            return FetchOutcome::Error;
        }

        DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), nullptr,
                                                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            outErrorCode = "NETWORK_ERROR";
            outErrorMessage = "WinHttpOpenRequest 失败";
            return FetchOutcome::Error;
        }

        auto cleanup = [&]() {
            WinHttpCloseHandle(hRequest);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
        };

        // Attach X-Client-Id and optional Range header
        std::wostringstream hdrs;
        if (!req.clientId.empty()) {
            hdrs << L"X-Client-Id: " << Utf8ToWide(req.clientId) << L"\r\n";
        }
        if (resumeOffset > 0) {
            hdrs << L"Range: bytes=" << resumeOffset << L"-\r\n";
        }
        std::wstring headersStr = hdrs.str();
        if (!headersStr.empty()) {
            WinHttpAddRequestHeaders(hRequest, headersStr.c_str(), static_cast<DWORD>(headersStr.size()),
                                     WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
        }

        if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD err = GetLastError();
            cleanup();
            if (shuttingDown_.load() || (cancelFlag && cancelFlag->load())) {
                outErrorCode = "CANCELLED";
                outErrorMessage = "下载已取消";
                return FetchOutcome::Cancelled;
            }
            outErrorCode = "NETWORK_ERROR";
            outErrorMessage = "网络请求失败 (WinHTTP error " + std::to_string(err) + ")";
            return FetchOutcome::Error;
        }

        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);

        // Capture server-provided X-Content-SHA256 only if it is a valid 64-char hex digest
        if (inOutExpectedSha256.empty()) {
            wchar_t shaBuf[128]{};
            DWORD shaSize = sizeof(shaBuf);
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CUSTOM, L"X-Content-SHA256",
                                    shaBuf, &shaSize, WINHTTP_NO_HEADER_INDEX)) {
                std::string candidate = ToLowerAscii(Trim(WideToUtf8(shaBuf)));
                if (candidate.size() == 64 &&
                    std::all_of(candidate.begin(), candidate.end(), [](unsigned char c) { return std::isxdigit(c) != 0; })) {
                    inOutExpectedSha256 = candidate;
                }
            }
        }

        if (statusCode == 416 && resumeOffset > 0) {
            // Check if .part is already complete
            wchar_t crBuf[128]{};
            DWORD crSize = sizeof(crBuf);
            int64_t rangeTotal = 0;
            bool hasTotal = WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_RANGE,
                                                WINHTTP_HEADER_NAME_BY_INDEX, crBuf, &crSize, WINHTTP_NO_HEADER_INDEX) &&
                            ParseContentRangeTotal(crBuf, rangeTotal);
            cleanup();
            if (!inOutExpectedSha256.empty() && hasTotal && resumeOffset == rangeTotal) {
                Logger::Info("DownloadManager: Existing .part already complete for " + req.id + " (" + std::to_string(resumeOffset) + " bytes)");
                outFinalSize = resumeOffset;
                return FetchOutcome::Ok;
            }
            // Stale/oversized .part: delete and retry full download from 0
            needFullRetry = true;
            return FetchOutcome::Error;
        }

        if (statusCode == 404) {
            cleanup();
            outErrorCode = "HTTP_404";
            outErrorMessage = "壁纸资源不存在 (HTTP 404)";
            return FetchOutcome::Error;
        }
        if (statusCode == 429) {
            cleanup();
            outErrorCode = "HTTP_429";
            outErrorMessage = "请求过于频繁，请稍后重试 (HTTP 429)";
            return FetchOutcome::Error;
        }
        if (statusCode >= 500) {
            cleanup();
            outErrorCode = "HTTP_5XX";
            outErrorMessage = "服务器异常 (HTTP " + std::to_string(statusCode) + ")";
            return FetchOutcome::Error;
        }
        if (statusCode != 200 && statusCode != 206) {
            cleanup();
            outErrorCode = statusCode == 408 ? "NETWORK_ERROR" : "HTTP_REJECTED";
            outErrorMessage = "HTTP 状态码异常: " + std::to_string(statusCode);
            return FetchOutcome::Error;
        }

        bool isResuming = (statusCode == 206 && resumeOffset > 0);
        int64_t totalBytes = req.fileSize;

        int64_t wireSize = -1;
        wchar_t clBuf[64]{};
        DWORD clSize = sizeof(clBuf);
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                                clBuf, &clSize, WINHTTP_NO_HEADER_INDEX)) {
            try { wireSize = std::stoll(WideToUtf8(clBuf)); } catch (...) {}
        }
        if (statusCode == 206) {
            wchar_t crBuf[128]{};
            DWORD crSize = sizeof(crBuf);
            bool valid = WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_RANGE,
                WINHTTP_HEADER_NAME_BY_INDEX, crBuf, &crSize, WINHTTP_NO_HEADER_INDEX);
            std::istringstream fields(WideToUtf8(crBuf));
            std::string unit;
            char dash{}, slash{}, extra{};
            int64_t first{}, last{}, total{};
            valid = valid && (fields >> unit >> first >> dash >> last >> slash >> total) &&
                !(fields >> extra) && unit == "bytes" && dash == '-' && slash == '/' &&
                first == resumeOffset && last >= first && total > 0 && last == total - 1 &&
                (wireSize < 0 || wireSize == total - first);
            if (!valid) {
                cleanup();
                needFullRetry = resumeOffset > 0;
                outErrorCode = "INVALID_RANGE";
                outErrorMessage = "服务器返回的续传范围不完整，请重试";
                return FetchOutcome::Error;
            }
            totalBytes = total;
            Logger::Info("DownloadManager: HTTP 206 validated at " + std::to_string(resumeOffset));
        } else if (wireSize >= 0) {
            totalBytes = wireSize;
        }

        std::fstream fs;
        if (isResuming) {
            fs.open(partPath, std::ios::in | std::ios::out | std::ios::binary | std::ios::ate);
        } else {
            fs.open(partPath, std::ios::out | std::ios::binary | std::ios::trunc);
        }
        if (!fs.is_open()) {
            cleanup();
            outErrorCode = "DISK_FULL";
            outErrorMessage = "无法写入断点缓存文件: " + WideToUtf8(partPath.wstring());
            return FetchOutcome::Error;
        }

        int64_t received = isResuming ? resumeOffset : 0;
        std::vector<char> buf(65536);

        auto lastEmit = std::chrono::steady_clock::now();
        auto speedWindowStart = lastEmit;
        int64_t speedWindowBytes = 0;
        int64_t currentSpeed = 0;

        SlowLinkAssist assist;
        const auto transferStart = lastEmit;
        const auto initialBytes = received;
        auto reportedBytes = received;
        // Initial progress snapshot
        {
            DownloadTask snap;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                UpdateTaskLocked(req.id, [&](DownloadTask& t) {
                    t.status = "downloading";
                    t.receivedBytes = received;
                    t.totalBytes = totalBytes;
                    t.percent = (totalBytes > 0) ? static_cast<int>(std::min<int64_t>(99, (received * 100) / totalBytes)) : 0;
                    t.speedBytesPerSec = 0;
                    t.etaSeconds = -1;
                    snap = t;
                });
            }
            EmitProgress(snap);
            EmitTasksSnapshot();
        }

        while (true) {
            if (shuttingDown_.load() || (cancelFlag && cancelFlag->load())) {
                fs.flush();
                fs.close();
                cleanup();
                outErrorCode = "CANCELLED";
                outErrorMessage = "下载已取消";
                return FetchOutcome::Cancelled;
            }

            const DWORD toRead = static_cast<DWORD>(buf.size());
            DWORD bytesRead = 0;
            const bool readOk = WinHttpReadData(hRequest, buf.data(), toRead, &bytesRead) != FALSE;
            if (!readOk || bytesRead == 0) {
                if (received < totalBytes) assist.AppendAvailable(fs, received, true);
                if (!readOk && (totalBytes <= 0 || received != totalBytes)) {
                    fs.flush();
                    fs.close();
                    cleanup();
                    outErrorCode = fs ? "NETWORK_ERROR" : "DISK_FULL";
                    outErrorMessage = fs ? "下载数据中断" : "写入下载缓存失败，请检查磁盘空间";
                    return FetchOutcome::Error;
                }
                break;
            }

            fs.write(buf.data(), static_cast<std::streamsize>(bytesRead));
            if (!fs.good()) {
                fs.close();
                cleanup();
                outErrorCode = "DISK_FULL";
                outErrorMessage = "写入本地文件失败（可能磁盘空间不足）";
                return FetchOutcome::Error;
            }

            received += bytesRead;


            auto now = std::chrono::steady_clock::now();
            auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastEmit).count();
            const auto runningMs = std::chrono::duration_cast<std::chrono::milliseconds>(now-transferStart).count();
            // Don't fan out fast downloads, unknown payloads or unhashed third-party files.
            if (!assist.started && runningMs >= 1600 && totalBytes == req.fileSize &&
                totalBytes-received >= 1536*1024 && inOutExpectedSha256.size()==64 &&
                (received-initialBytes)*1000/runningMs < 320*1024 && cancelFlag) {
                Logger::Info("DownloadManager: slow link, requesting two verified ranges for " + req.id);
                assist.Begin(host,uc.nPort,path,flags,req.clientId,received,totalBytes,cancelFlag);
            }
            if (received < totalBytes && assist.started) {
                assist.AppendAvailable(fs, received, false);
                if (!fs || received == totalBytes) {
                    if (fs) Logger::Info("DownloadManager: completed with range assistance for " + req.id);
                    break;
                }
            }
            if (elapsedMs >= 150) {
                const auto visible = assist.Progress(received);
                speedWindowBytes += std::max<int64_t>(0, visible - reportedBytes);
                reportedBytes = visible;
                auto winMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - speedWindowStart).count();
                if (winMs > 0) {
                    currentSpeed = (speedWindowBytes * 1000) / winMs;
                }
                if (winMs >= 800) {
                    speedWindowStart = now;
                    speedWindowBytes = 0;
                }

                int64_t eta = (totalBytes > visible && currentSpeed > 0)
                    ? ((totalBytes - visible) / currentSpeed)
                    : -1;
                int pct = (totalBytes > 0)
                    ? static_cast<int>(std::min<int64_t>(99, (visible * 100) / totalBytes))
                    : 50;

                DownloadTask snap;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    UpdateTaskLocked(req.id, [&](DownloadTask& t) {
                        t.status = "downloading";
                        t.receivedBytes = visible;
                        t.totalBytes = totalBytes;
                        t.percent = pct;
                        t.speedBytesPerSec = currentSpeed;
                        t.etaSeconds = eta;
                        snap = t;
                    });
                }
                EmitProgress(snap);
                lastEmit = now;
            }
        }

        fs.flush();
        fs.close();
        cleanup();

        if (shuttingDown_.load() || (cancelFlag && cancelFlag->load())) {
            outErrorCode = "CANCELLED";
            outErrorMessage = "下载已取消";
            return FetchOutcome::Cancelled;
        }

        if (!fs || std::filesystem::file_size(partPath, ec) != static_cast<uintmax_t>(received) || ec) {
            outErrorCode = "DISK_FULL";
            outErrorMessage = "写入下载缓存失败，请检查磁盘空间";
            return FetchOutcome::Error;
        }
        if (received <= 0 || (totalBytes > 0 && totalBytes != received)) {
            outErrorCode = "INCOMPLETE";
            outErrorMessage = "下载内容不完整，请重试续传";
            return FetchOutcome::Error;
        }
        outFinalSize = received;
        return FetchOutcome::Ok;
    };

    bool needFullRetry = false;
    FetchOutcome outcome = attemptTransfer(existingSize, needFullRetry);
    if (outcome == FetchOutcome::Error && needFullRetry && !shuttingDown_.load() && !cancelFlag->load()) {
        inOutExpectedSha256 = ToLowerAscii(Trim(req.sha256));
        outcome = attemptTransfer(0, needFullRetry);
    }
    // Both endpoints publish the same immutable item. Change the host only for a
    // catalog-pinned digest and length, never for a custom server or an HTTP refusal.
    // An initial TCP failure leaves no part file. In that case restart at zero.
    if (canSwitch && outcome == FetchOutcome::Error && !shuttingDown_ && !cancelFlag->load() &&
        (outErrorCode == "NETWORK_ERROR" || outErrorCode == "INCOMPLETE" || outErrorCode == "HTTP_5XX")) {
        const bool exists=std::filesystem::exists(partPath,ec);
        if (!ec) {
            const auto size=exists ? std::filesystem::file_size(partPath,ec) : uintmax_t{0};
            if (!ec && size < static_cast<uintmax_t>(req.fileSize)) {
                fullUrl=backupUrl;
                Logger::Info("DownloadManager: retry on alternate public origin at " + std::to_string(size));
                outcome=attemptTransfer(static_cast<int64_t>(size),needFullRetry);
                if (outcome == FetchOutcome::Error && needFullRetry && !shuttingDown_ && !cancelFlag->load())
                    outcome=attemptTransfer(0,needFullRetry);
            }
        }
    }
    // The .part file is always a contiguous prefix. Verify the final SHA before installation.
    for (int retry = 0; retry < 2 && outcome == FetchOutcome::Error &&
         (outErrorCode == "NETWORK_ERROR" || outErrorCode == "INCOMPLETE") &&
         inOutExpectedSha256.size() == 64 && !shuttingDown_ && !cancelFlag->load(); ++retry) {
        const auto size = std::filesystem::file_size(partPath, ec);
        if (ec || size >= static_cast<uintmax_t>(req.fileSize) || (size == 0 && retry > 0)) break;
        Logger::Info("DownloadManager: auto-resume at " + std::to_string(size));
        outcome = attemptTransfer(static_cast<int64_t>(size), needFullRetry);
        if (outcome == FetchOutcome::Error && needFullRetry && !shuttingDown_ && !cancelFlag->load())
            outcome = attemptTransfer(0, needFullRetry);
    }
    if (outcome == FetchOutcome::Ok) { outErrorCode.clear(); outErrorMessage.clear(); }
    return outcome;
}

bool DownloadManager::DownloadSimpleFile(
    const std::string& url,
    const std::string& clientId,
    const std::filesystem::path& outFile,
    const std::shared_ptr<std::atomic<bool>>& cancelFlag,
    std::string& outError
) {
    std::wstring wurl = Utf8ToWide(url);
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[512]{};
    wchar_t pathBuf[2048]{};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(hostBuf));
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));

    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        outError = "Invalid URL";
        return false;
    }

    std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (path.empty()) path = L"/";
    bool isHttps = (uc.nScheme == INTERNET_SCHEME_HTTPS);

    HINTERNET hSession = WinHttpOpen(
        L"RotatingBlack/1.7.6 (Windows NT 10.0; Win64; x64)",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0
    );
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 3000, 5000, 5000, 5000);
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), uc.nPort, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return false; }

    DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return false; }

    if (!clientId.empty()) {
        std::wstring hdr = L"X-Client-Id: " + Utf8ToWide(clientId) + L"\r\n";
        WinHttpAddRequestHeaders(hRequest, hdr.c_str(), static_cast<DWORD>(hdr.size()), WINHTTP_ADDREQ_FLAG_ADD);
    }

    auto cleanup = [&]() {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
    };

    if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(hRequest, nullptr)) {
        cleanup();
        return false;
    }

    DWORD statusCode = 0, statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
    if (statusCode < 200 || statusCode >= 300) {
        cleanup();
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(outFile.parent_path(), ec);
    std::ofstream ofs(outFile, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) { cleanup(); return false; }

    bool complete = false;
    size_t size = 0;
    std::vector<char> buf(32768);
    while (!shuttingDown_.load() && !cancelFlag->load()) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail)) break;
        if (avail == 0) { complete = size > 0; break; }
        DWORD toRead = std::min<DWORD>(avail, static_cast<DWORD>(buf.size()));
        DWORD bytesRead = 0;
        if (!WinHttpReadData(hRequest, buf.data(), toRead, &bytesRead) || bytesRead == 0) break;
        size += bytesRead;
        if (size > 10 * 1024 * 1024) break;
        ofs.write(buf.data(), static_cast<std::streamsize>(bytesRead));
        if (!ofs) break;
    }
    ofs.flush();
    ofs.close();
    cleanup();
    if (!complete || !ofs) {
        std::filesystem::remove(outFile, ec);
        return false;
    }
    return true;
}

bool DownloadManager::ExtractZipSilent(const std::filesystem::path& zipPath,
                                       const std::filesystem::path& destDir,
                                       const std::shared_ptr<std::atomic<bool>>& cancelFlag,
                                       std::string& outError) {
    std::error_code ec;
    std::filesystem::create_directories(destDir, ec);

    std::wstring cmd = L"tar.exe -xf \"" + zipPath.wstring() + L"\" -C \"" + destDir.wstring() + L"\"";
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(
        nullptr,
        cmdBuf.data(),
        nullptr,
        nullptr,
        FALSE,
        CREATE_NO_WINDOW,
        nullptr,
        destDir.wstring().c_str(),
        &si,
        &pi
    );

    if (!ok) {
        outError = "启动解压进程 tar.exe 失败 (err=" + std::to_string(GetLastError()) + ")";
        return false;
    }

    const auto started = GetTickCount64();
    while (WaitForSingleObject(pi.hProcess, 100) == WAIT_TIMEOUT) {
        if (shuttingDown_.load() || cancelFlag->load() || GetTickCount64() - started >= 60000) {
            TerminateProcess(pi.hProcess, ERROR_CANCELLED);
            WaitForSingleObject(pi.hProcess, 3000);
            break;
        }
    }
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (exitCode != 0) {
        outError = "解压网页壁纸包失败 (tar exitCode=" + std::to_string(exitCode) + ")";
        return false;
    }
    return true;
}

bool DownloadManager::RunDownloadSyncForTest(const DownloadRequest& req,
                                             WallpaperItem& outItem,
                                             std::string& outErrCode,
                                             std::string& outErrMsg) {
    outErrCode.clear();
    outErrMsg.clear();
    QueuedJob job;
    job.req = req;
    job.cancelFlag = std::make_shared<std::atomic<bool>>(false);
    job.purgeOnCancel = std::make_shared<std::atomic<bool>>(false);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        activeIds_.insert(req.id);
        DownloadTask t;
        t.wallpaperId = req.id;
        t.title = req.title;
        t.type = req.type;
        t.status = "queued";
        tasks_[req.id] = t;
    }

    ExecuteJob(job, &outItem, &outErrCode, &outErrMsg);
    return outErrCode.empty();
}

void DownloadManager::ExecuteJob(const QueuedJob& job,
                                 WallpaperItem* outItemForTest,
                                 std::string* outErrCodeForTest,
                                 std::string* outErrMsgForTest) {
    const DownloadRequest& req = job.req;
    std::string safeId = SanitizeId(req.id);
    std::filesystem::path partPath = GetDownloadsCacheDir() / Utf8ToWide(safeId + ".part");
    std::filesystem::path metaPath = GetDownloadsCacheDir() / Utf8ToWide(safeId + ".meta.json");

    auto failTask = [&](const std::string& errCode, const std::string& errMsg) {
        Logger::Error("DownloadManager: Failed id=" + req.id + " [" + errCode + "] " + errMsg);
        if (outErrCodeForTest) *outErrCodeForTest = errCode;
        if (outErrMsgForTest) *outErrMsgForTest = errMsg;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            UpdateTaskLocked(req.id, [&](DownloadTask& t) {
                t.status = (errCode == "CANCELLED") ? "cancelled" : "failed";
                t.errorCode = errCode;
                t.errorMessage = errMsg;
                t.speedBytesPerSec = 0;
                t.etaSeconds = -1;
            });
            activeIds_.erase(req.id);
            activeCancelFlags_.erase(req.id);
            activePurgeFlags_.erase(req.id);
        }
        EmitTasksSnapshot();
        if (errCode != "CANCELLED" && callbacks_.onError) {
            callbacks_.onError(req.id, errCode, errMsg);
        }
    };

    std::string expectedSha256 = ToLowerAscii(Trim(req.sha256));
    int64_t finalSize = 0;
    std::string errCode, errMsg;

    Logger::Info("DownloadManager: Starting resumable download id=" + req.id +
                 " v" + std::to_string(req.version));

    FetchOutcome fetchRes = DownloadResumableToPart(
        req, partPath, metaPath, job.cancelFlag, expectedSha256, finalSize, errCode, errMsg);

    auto cancelled = [&] { return shuttingDown_.load() || job.cancelFlag->load(); };
    auto finishCancelled = [&] {
        if (job.purgeOnCancel->load()) RemovePartAndMeta(partPath, metaPath);
        failTask("CANCELLED", "下载已取消");
    };
    if (fetchRes == FetchOutcome::Cancelled || cancelled()) {
        finishCancelled();
        return;
    }
    if (fetchRes == FetchOutcome::Error) {
        failTask(errCode, errMsg);
        return;
    }

    // Stage: verifying (CNG SHA-256)
    {
        DownloadTask snap;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            UpdateTaskLocked(req.id, [&](DownloadTask& t) {
                t.status = "verifying";
                t.receivedBytes = finalSize;
                t.totalBytes = std::max(t.totalBytes, finalSize);
                t.percent = std::max(t.percent, 95);
                t.speedBytesPerSec = 0;
                t.etaSeconds = 0;
                snap = t;
            });
        }
        EmitProgress(snap);
        EmitTasksSnapshot();
    }

    std::string actualSha256;
    std::string shaErr;
    if (!ComputeFileSha256Hex(partPath, actualSha256, shaErr)) {
        RemovePartAndMeta(partPath, metaPath);
        failTask("HASH_MISMATCH", "SHA-256 计算失败: " + shaErr);
        return;
    }

    if (cancelled()) { finishCancelled(); return; }
    if (!expectedSha256.empty() && actualSha256 != expectedSha256) {
        Logger::Error("DownloadManager: SHA-256 mismatch for " + req.id +
                      " expected=" + expectedSha256 + " actual=" + actualSha256);
        RemovePartAndMeta(partPath, metaPath);
        failTask("HASH_MISMATCH", "文件完整性校验失败（SHA-256 不匹配），已清除损坏缓存");
        return;
    }

    Logger::Info("DownloadManager: SHA-256 verified for " + req.id + " (" + actualSha256.substr(0, 12) + "...)");

    std::filesystem::path itemDir = GetWallpapersDir() / Utf8ToWide(safeId);
    std::error_code ec;
    const auto staging = GetWallpapersDir() / Utf8ToWide("." + GenerateId("install"));
    if (!std::filesystem::create_directory(staging, ec)) {
        failTask("INSTALL_FAILED", "无法创建安装目录，请检查目录权限");
        return;
    }
    struct StagingGuard {
        std::filesystem::path path;
        ~StagingGuard() {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    } guard{staging};

    // The UI matches the official item's SHA, version and cover revision. Accept
    // only a content key, never a path from the UI, and verify the installed bytes.
    std::string fullThumbUrl = ResolveUrl(req.storeBaseUrl, req.thumbnailUrl);
    std::filesystem::path thumbInstalledPath;
    const auto& key = req.packagedCoverKey;
    if (!fullThumbUrl.empty() && key.size() == 24 &&
        key.find_first_not_of("0123456789abcdef") == std::string::npos) {
        const auto source = GetExecutableDir() / "ui" / "assets" / ("cover-" + key + ".webp");
        const auto name = ToLowerAscii(req.fileName) == "thumb.webp" ? "cover.webp" : "thumb.webp";
        const auto staged = staging / name;
        std::string hash, error;
        if (std::filesystem::file_size(source, ec) <= 4 * 1024 * 1024 && !ec &&
            std::filesystem::copy_file(source, staged, ec) &&
            ComputeFileSha256Hex(staged, hash, error) && hash.starts_with(key)) {
            thumbInstalledPath = itemDir / name;
        } else {
            std::filesystem::remove(staged, ec);
        }
    }
    if (thumbInstalledPath.empty() && !fullThumbUrl.empty()) {
        std::string thumbExt = ".png";
        std::string lowerThumb = ToLowerAscii(fullThumbUrl);
        if (lowerThumb.find(".jpg") != std::string::npos || lowerThumb.find(".jpeg") != std::string::npos) thumbExt = ".jpg";
        else if (lowerThumb.find(".webp") != std::string::npos) thumbExt = ".webp";
        else if (lowerThumb.find(".gif") != std::string::npos) thumbExt = ".gif";

        auto cachedThumb = GetThumbnailsCacheDir() / Utf8ToWide(safeId + thumbExt);
        std::string tErr;
        bool thumbOK=DownloadSimpleFile(fullThumbUrl, req.clientId, cachedThumb, job.cancelFlag, tErr);
        if (!thumbOK && !cancelled() && IsOfficialStore(req.storeBaseUrl) && req.thumbnailUrl == "/api/thumb/"+req.id) {
            thumbOK=DownloadSimpleFile(ResolveUrl(BackupStore(req.storeBaseUrl),req.thumbnailUrl),
                                       req.clientId,cachedThumb,job.cancelFlag,tErr);
        }
        if (thumbOK) {
            const auto thumbName = (ToLowerAscii(req.fileName) == "thumb" + thumbExt ? "cover" : "thumb") + thumbExt;
            thumbInstalledPath = itemDir / Utf8ToWide(thumbName);
            std::filesystem::copy_file(cachedThumb, staging / thumbInstalledPath.filename(),
                                       std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) thumbInstalledPath.clear();
        }
    }

    std::string fileName = req.fileName;
    if (fileName.empty()) {
        if (req.type == "web") fileName = safeId + ".zip";
        else if (req.type == "video") fileName = safeId + ".mp4";
        else fileName = safeId + ".png";
    }

    if (fileName == "." || fileName == ".." || fileName.find_first_of("/\\:") != std::string::npos ||
        ToLowerAscii(fileName) == "manifest.json" || fileName.find('\0') != std::string::npos) {
        failTask("INSTALL_FAILED", "文件名无效，请刷新商店目录");
        return;
    }
    if (cancelled()) { finishCancelled(); return; }
    WallpaperItem item;
    item.id = req.id;
    item.storeId = req.storeId.empty() ? req.id : req.storeId;
    item.version = std::max(1, req.version);
    item.sha256 = actualSha256;
    item.title = req.title.empty() ? req.id : req.title;
    item.description = req.description;
    item.author = req.author.empty() ? "官方商店" : req.author;
    item.type = req.type;
    item.category = req.category.empty() ? "abstract" : req.category;
    item.tags = req.tags;
    item.resolution = req.resolution;
    item.fileSize = finalSize;
    item.source = "store";
    item.favorite = false;
    item.createdAt = CurrentIsoTimestamp();

    if (req.type == "web") {
        // Stage: extracting
        {
            DownloadTask snap;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                UpdateTaskLocked(req.id, [&](DownloadTask& t) {
                    t.status = "extracting";
                    t.percent = std::max(t.percent, 97);
                    snap = t;
                });
            }
            EmitProgress(snap);
            EmitTasksSnapshot();
        }

        const auto stagingDir = staging / L"web";
        std::filesystem::path webDir = itemDir / L"web";
        std::filesystem::remove_all(stagingDir, ec);

        std::string zipErr;
        if (!ExtractZipSilent(partPath, stagingDir, job.cancelFlag, zipErr)) {
            if (cancelled()) { finishCancelled(); return; }
            std::filesystem::remove_all(stagingDir, ec);
            failTask("EXTRACT_FAILED", zipErr);
            return;
        }

        // Locate index.html inside stagingDir
        std::filesystem::path entrySubpath;
        std::string entryFile = "index.html";
        bool foundIndex = std::filesystem::is_regular_file(stagingDir / L"index.html", ec);
        if (!foundIndex) {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(stagingDir, ec)) {
                if (entry.is_regular_file() &&
                    ToLowerAscii(WideToUtf8(entry.path().filename().wstring())) == "index.html") {
                    entrySubpath = std::filesystem::relative(entry.path().parent_path(), stagingDir, ec);
                    entryFile = WideToUtf8(entry.path().filename().wstring());
                    foundIndex = true;
                    break;
                }
            }
        }
        if (!foundIndex) {
            std::filesystem::remove_all(stagingDir, ec);
            failTask("EXTRACT_FAILED", "网页壁纸包缺少 index.html 入口文件");
            return;
        }

        std::filesystem::path finalWebRoot = entrySubpath.empty() ? webDir : (webDir / entrySubpath);
        item.localPath = WideToUtf8(finalWebRoot.wstring());
        item.entryFile = entryFile;
        if (!RecordWebFiles(item, stagingDir)) {
            failTask("INSTALL_FAILED", "无法确认网页资源，请检查文件权限或链接");
            return;
        }

    } else {
        const auto destFile = itemDir / Utf8ToWide(fileName);
        // Keep the complete .part until both the files and library index are committed.
        const auto stagedFile = staging / destFile.filename();
        if (!std::filesystem::copy_file(partPath, stagedFile, ec) ||
            std::filesystem::file_size(stagedFile, ec) != static_cast<uintmax_t>(finalSize) || ec) {
            failTask("INSTALL_FAILED", "安装文件失败，请检查磁盘空间或文件占用");
            return;
        }
        item.localPath = WideToUtf8(destFile.wstring());
        item.fileIdentity = WallpaperFileIdentity(stagedFile);
        item.entryFile = fileName;
        if (thumbInstalledPath.empty() && req.type == "image") {
            thumbInstalledPath = destFile;
        }
    }

    if (!thumbInstalledPath.empty()) {
        item.thumbnailPath = WideToUtf8(thumbInstalledPath.wstring());
        item.thumbnailUrl = LocalPathToDataUrl(thumbInstalledPath);
    } else {
        item.thumbnailUrl = fullThumbUrl;
    }

    // Write manifest.json inside wallpapers/<id>/
    {
        json manifest = {
            {"id", item.id},
            {"storeId", item.storeId},
            {"version", item.version},
            {"sha256", item.sha256},
            {"type", item.type},
            {"entryFile", item.entryFile},
            {"fileSize", item.fileSize},
            {"downloadedAt", item.createdAt}
        };
        std::ofstream mofs(staging / L"manifest.json", std::ios::binary | std::ios::trunc);
        mofs << manifest.dump(2);
        mofs.close();
        if (!mofs) { failTask("INSTALL_FAILED", "无法保存安装清单"); return; }
    }

    for (const auto& file : {staging / L"manifest.json", staging / thumbInstalledPath.filename()}) {
        if (file.filename().empty() || file.filename() == Utf8ToWide(item.entryFile)) continue;
        item.installFiles[WideToUtf8(file.filename().wstring())] = WallpaperFileIdentity(file);
    }
    // No cancellation after this boundary. Acknowledgement and rollback run on the UI thread.
    {
        std::lock_guard lock(mutex_);
        activeCancelFlags_.erase(req.id);
        activePurgeFlags_.erase(req.id);
    }
    if (cancelled()) { finishCancelled(); return; }
    const auto previous = GetWallpapersDir() / Utf8ToWide(".previous-" + safeId);
    const bool replacing = std::filesystem::exists(itemDir, ec);
    if (ec || std::filesystem::exists(previous, ec) || ec) {
        failTask("INSTALL_FAILED", "上一次安装待恢复，请退出并重新启动");
        return;
    }
    if (replacing) {
        if (!std::filesystem::is_regular_file(itemDir / L"manifest.json", ec)) {
            failTask("INSTALL_FAILED", "安装目录已被占用，已保留原文件");
            return;
        }
        std::filesystem::rename(itemDir, previous, ec);
        if (ec) { failTask("INSTALL_FAILED", "旧壁纸文件被占用，请停止播放后重试"); return; }
    }
    std::filesystem::rename(staging, itemDir, ec);
    if (ec) {
        if (replacing) std::filesystem::rename(previous, itemDir, ec);
        failTask("INSTALL_FAILED", "安装目录切换失败，已保留原文件");
        return;
    }
    if (outItemForTest) *outItemForTest = item;
    DownloadTask finalSnap;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        UpdateTaskLocked(req.id, [&](DownloadTask& t) {
            t.status = "applying";
            t.receivedBytes = finalSize;
            t.totalBytes = std::max(t.totalBytes, finalSize);
            t.percent = 99;
            t.speedBytesPerSec = 0;
            t.etaSeconds = 0;
            t.errorCode.clear();
            t.errorMessage.clear();
            finalSnap = t;
        });
    }
    EmitProgress(finalSnap);
    EmitTasksSnapshot();

    if (!outItemForTest && callbacks_.onComplete) {
        callbacks_.onComplete(item, req.autoApplyMonitorId);
    } else {
        FinalizeInstall(req.id, true);
    }
}

} // namespace wcc
