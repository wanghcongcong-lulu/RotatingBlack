#pragma once

#include "core/Types.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace wcc {

inline constexpr auto kStoreWorker = "https://rotating-black-store.macdock-cc.workers.dev";
inline constexpr auto kStoreWebsite = "https://rotating-black.pages.dev";
inline bool IsOfficialStore(const std::string& base) {
    return base == kStoreWorker || base == kStoreWebsite;
}
inline std::string BackupStore(const std::string& base) {
    return base == kStoreWebsite ? kStoreWorker : kStoreWebsite;
}

struct DownloadRequest {
    std::string id;
    std::string storeId;
    int version = 1;
    std::string sha256;
    std::string title;
    std::string description;
    std::string author;
    std::string type; // "video" | "web" | "image"
    std::string category;
    std::vector<std::string> tags;
    std::string resolution;
    int64_t fileSize = 0;
    std::string downloadUrl;
    std::string thumbnailUrl;
    std::string packagedCoverKey;
    std::string fileName;
    std::string storeBaseUrl;
    std::string clientId;
    std::string autoApplyMonitorId;
};

struct DownloadProgressEvent {
    std::string id;
    std::string wallpaperId;
    std::string stage;
    std::string status;
    int64_t receivedBytes = 0;
    int64_t totalBytes = 0;
    int percent = 0;
    int64_t speedBytesPerSec = 0;
    int64_t etaSeconds = -1;
};

struct DownloadCallbacks {
    std::function<void(const DownloadProgressEvent&)> onProgress;
    std::function<void(const std::vector<DownloadTask>&)> onTasksChanged;
    std::function<void(const WallpaperItem&, const std::string& autoApplyMonitorId)> onComplete;
    std::function<void(const std::string& id, const std::string& errorCode, const std::string& errorMessage)> onError;
};

class DownloadManager {
public:
    DownloadManager();
    ~DownloadManager();

    void SetCallbacks(DownloadCallbacks callbacks);

    bool StartDownload(const DownloadRequest& req);
    bool CancelDownload(const std::string& wallpaperId, bool purgePart = false);
    bool RetryDownload(const std::string& wallpaperId);
    void ForgetFinished(const std::set<std::string>& wallpaperIds);

    // The UI thread acknowledges installation only after the library index was saved.
    void FinalizeInstall(const std::string& wallpaperId, bool indexed);
    static void RecoverInterruptedInstalls(const std::vector<WallpaperItem>& library);

    std::vector<DownloadTask> GetTasks() const;
    std::set<std::string> GetActiveSafeIds() const;

    // Helper for automated self-testing (Range resume + SHA-256)
    bool RunDownloadSyncForTest(const DownloadRequest& req, WallpaperItem& outItem, std::string& outErrCode, std::string& outErrMsg);

    void Shutdown();

private:
    struct QueuedJob {
        DownloadRequest req;
        std::shared_ptr<std::atomic<bool>> cancelFlag;
        std::shared_ptr<std::atomic<bool>> purgeOnCancel;
    };

    void EnsureWorkersStartedLocked();
    void WorkerLoop();
    void ExecuteJob(const QueuedJob& job, WallpaperItem* outItemForTest = nullptr,
                    std::string* outErrCodeForTest = nullptr, std::string* outErrMsgForTest = nullptr);

    void UpdateTaskLocked(const std::string& id, const std::function<void(DownloadTask&)>& mutator);
    void EmitTasksSnapshot();
    void EmitProgress(const DownloadTask& task);

    enum class FetchOutcome {
        Ok,
        Cancelled,
        Error
    };

    FetchOutcome DownloadResumableToPart(
        const DownloadRequest& req,
        const std::filesystem::path& partPath,
        const std::filesystem::path& metaPath,
        const std::shared_ptr<std::atomic<bool>>& cancelFlag,
        std::string& inOutExpectedSha256,
        int64_t& outFinalSize,
        std::string& outErrorCode,
        std::string& outErrorMessage
    );

    bool DownloadSimpleFile(
        const std::string& url,
        const std::string& clientId,
        const std::filesystem::path& outFile,
        const std::shared_ptr<std::atomic<bool>>& cancelFlag,
        std::string& outError
    );

    bool ExtractZipSilent(
        const std::filesystem::path& zipPath,
        const std::filesystem::path& destDir,
        const std::shared_ptr<std::atomic<bool>>& cancelFlag,
        std::string& outError
    );

    static bool ParseContentRangeTotal(const std::wstring& header, int64_t& outTotal);
    static void RemovePartAndMeta(const std::filesystem::path& partPath, const std::filesystem::path& metaPath);

    static constexpr size_t kMaxWorkers = 2;

    std::atomic<bool> shuttingDown_{false};
    mutable std::mutex mutex_;
    std::condition_variable cv_;

    DownloadCallbacks callbacks_;
    bool workersStarted_ = false;
    std::vector<std::thread> workers_;
    std::deque<QueuedJob> pendingQueue_;

    std::map<std::string, DownloadTask> tasks_;
    std::vector<std::string> taskOrder_; // most recent first
    std::map<std::string, DownloadRequest> savedRequests_;
    std::map<std::string, std::shared_ptr<std::atomic<bool>>> activeCancelFlags_;
    std::map<std::string, std::shared_ptr<std::atomic<bool>>> activePurgeFlags_;
    std::set<std::string> activeIds_;
};

} // namespace wcc
