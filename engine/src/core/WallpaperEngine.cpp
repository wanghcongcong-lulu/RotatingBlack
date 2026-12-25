#include "core/WallpaperEngine.h"
#include "core/WallpaperFiles.h"
#include "renderers/ImageRenderer.h"
#include "renderers/VideoRenderer.h"
#include "renderers/WebRenderer.h"
#include "system/AutoStart.h"
#include "core/DataLocation.h"
#include "system/FilePicker.h"
#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <mfapi.h>
#include <wtsapi32.h>
#include <shellapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>

namespace wcc {

using Microsoft::WRL::ComPtr;

namespace {
constexpr wchar_t kDispatcherClass[] = L"WallpaperCC_EngineDispatcher";
constexpr UINT WM_WCC_RUN_TASKS = WM_APP + 20;
constexpr UINT WM_WCC_ACTIVATE_UI = WM_APP + 21;
constexpr UINT_PTR kTimerActivity = 1001;
constexpr UINT_PTR kTimerPlaylist = 1002;
constexpr UINT_PTR kTimerPlayback = 1003;

std::string DetectImageResolution(const std::filesystem::path& path) {
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
        return {};
    }
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(path.wstring().c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnDemand, &decoder))) {
        return {};
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return {};
    UINT w = 0, h = 0;
    if (SUCCEEDED(frame->GetSize(&w, &h)) && w > 0 && h > 0) {
        return std::to_string(w) + "x" + std::to_string(h);
    }
    return {};
}
} // namespace

WallpaperEngine::WallpaperEngine() = default;

WallpaperEngine::~WallpaperEngine() {
    Shutdown();
}

bool WallpaperEngine::CreateDispatcherWindow() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DispatcherWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kDispatcherClass;
    RegisterClassExW(&wc);

    // Must be a top-level (not HWND_MESSAGE) hidden window so it receives WM_DISPLAYCHANGE and TaskbarCreated broadcasts!
    dispatcherHwnd_ = CreateWindowExW(
        0,
        kDispatcherClass,
        L"Rotating Black Dispatcher",
        WS_OVERLAPPED,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        GetModuleHandleW(nullptr),
        this
    );
    return dispatcherHwnd_ != nullptr;
}

bool WallpaperEngine::Initialize(const EngineOptions& options) {
    options_ = options;
    msgTaskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");

    HRESULT mfHr = MFStartup(MF_VERSION);
    mediaStarted_ = SUCCEEDED(mfHr);
    if (!mediaStarted_) {
        Logger::Warn("MFStartup failed, hr=" + std::to_string(mfHr));
    }

    if (!CreateDispatcherWindow()) {
        Logger::Error("Failed to create engine dispatcher window.");
        return false;
    }

    settings_ = storage_.LoadSettings();
    settings_.autoStart = AutoStart::IsEnabled();
    const bool newClient = settings_.clientId.empty();
    if (newClient) {
        settings_.clientId = GenerateUuidV4();
        Logger::Info("Generated anonymous client ID.");
    }
    library_ = storage_.LoadWallpaperLibrary();
    std::erase_if(settings_.recentWallpaperIds, [this](const auto& id) { return !FindLibraryItem(id); });
    DownloadManager::RecoverInterruptedInstalls(library_);
    std::erase_if(settings_.lastAppliedByMonitor, [this](const auto& entry) { return !FindLibraryItem(entry.second); });
    if (!options.smokeTest) {
        bool adopted = false;
        for (auto& item : library_) adopted |= AdoptManagedCopy(item);
        if (adopted && !storage_.SaveWallpaperLibrary(library_))
            Logger::Warn("Could not persist managed file identities.");
    }
    auto playlists = storage_.LoadPlaylists();
    bool migrated = false;
    size_t index = 0;
    for (const auto& mon : monitorManager_.GetMonitors()) {
        auto legacy = "MONITOR_" + std::to_string(index++);
        auto old = settings_.lastAppliedByMonitor.extract(legacy);
        if (!old.empty()) {
            migrated = true;
            settings_.lastAppliedByMonitor.try_emplace(mon.id, old.mapped());
        }
        auto list = playlists.extract(legacy);
        if (!list.empty()) {
            migrated = true;
            list.mapped().monitorId = mon.id;
            playlists.try_emplace(mon.id, std::move(list.mapped()));
        }
    }
    if (!options.smokeTest) {
        if (migrated) {
            for (const auto* name : {L"settings.json", L"playlists.json"}) {
                auto path = storage_.DataDir() / name;
                std::error_code ec;
                if (std::filesystem::exists(path, ec)) {
                    std::filesystem::copy_file(path, path.wstring() + L".pre-1.6",
                                               std::filesystem::copy_options::skip_existing, ec);
                    if (ec) Logger::Warn("Could not back up display settings: " + ec.message());
                }
            }
            if (!storage_.SavePlaylists(playlists)) Logger::Warn("Display playlist migration was not saved.");
        }
        if (newClient || migrated) PersistPlaybackSettings();
    }
    for (auto& [_, list] : playlists) {
        std::set<std::string> seen;
        std::erase_if(list.wallpaperIds, [&](const auto& id) {
            return !FindLibraryItem(id) || !seen.insert(id).second;
        });
        if (list.currentIndex >= static_cast<int>(list.wallpaperIds.size())) list.currentIndex = 0;
        if (list.wallpaperIds.empty()) list.enabled = false;
    }
    playlistScheduler_.SetPlaylists(playlists);

    // Configure persistent download manager callbacks (all marshaled to UI thread)
    DownloadCallbacks dlCbs;
    dlCbs.onProgress = [this](const DownloadProgressEvent& ev) {
        PostUiTask([this, ev]() {
            EmitEvent("downloadProgress", json{
                {"id", ev.id},
                {"wallpaperId", ev.wallpaperId},
                {"stage", ev.stage},
                {"status", ev.status},
                {"receivedBytes", ev.receivedBytes},
                {"totalBytes", ev.totalBytes},
                {"percent", ev.percent},
                {"speedBytesPerSec", ev.speedBytesPerSec},
                {"etaSeconds", ev.etaSeconds}
            });
        });
    };
    dlCbs.onTasksChanged = [this](const std::vector<DownloadTask>&) {
        PostUiTask([this]() {
            if (shuttingDown_ || !mainWindow_.IsVisible()) return;
            // Multiple workers can finish out of order. Read the current state on delivery.
            EmitEvent("downloadTasksChanged", json{{"tasks", BuildDownloadTasksJson()}});
        });
    };
    dlCbs.onComplete = [this](const WallpaperItem& item, const std::string& autoApplyMon) {
        PostUiTask([this, item, autoApplyMon]() {
            auto next = library_;
            auto existing = std::find_if(next.begin(), next.end(), [&](const auto& entry) { return entry.id == item.id; });
            if (existing != next.end()) {
                const bool favorite = existing->favorite;
                *existing = item;
                existing->favorite = favorite;
            } else {
                next.insert(next.begin(), item);
            }
            const bool saved = storage_.SaveWallpaperLibrary(next);
            downloadManager_.FinalizeInstall(item.id, saved);
            if (!saved) return;
            library_ = std::move(next);
            if (shuttingDown_) return;

            // Refresh any monitor already displaying this wallpaper (seamless version upgrade)
            std::set<std::string> appliedMonitors;
            for (const auto& [monId, session] : sessions_) {
                if (session.wallpaperId == item.id) {
                    appliedMonitors.insert(monId);
                }
            }
            for (const auto& [id, wallpaper] : staticActiveByMonitor_) {
                if (wallpaper == item.id) appliedMonitors.insert(id);
            }
            for (const auto& [id, candidate] : pending_) {
                // Never interrupt an unrelated user-initiated switch to refresh the old version.
                if (candidate.wallpaperId == item.id) appliedMonitors.insert(id);
                else appliedMonitors.erase(id);
            }
            if (!autoApplyMon.empty()) {
                if (autoApplyMon == "all") {
                    for (const auto& m : monitorManager_.GetMonitors()) {
                        appliedMonitors.insert(m.id);
                    }
                } else {
                    appliedMonitors.insert(autoApplyMon);
                }
            }
            for (const auto& monId : appliedMonitors) {
                std::string err;
                if (!ApplyWallpaperToMonitor(monId, item.id, err, true,
                                             autoApplyMon == "all" || autoApplyMon == monId)) {
                    EmitToast("warning", "已下载，应用失败：" + err);
                }
            }

            EmitEvent("downloadComplete", json{
                {"id", item.id},
                {"wallpaperId", item.id},
                {"item", item.ToJson()},
                {"library", BuildLibraryJson()},
                {"monitors", BuildMonitorsJson()}
            });
            EmitStateChanged();
        });
    };
    dlCbs.onError = [this](const std::string& id, const std::string& errCode, const std::string& errMsg) {
        PostUiTask([this, id, errCode, errMsg]() {
            EmitEvent("downloadError", json{
                {"id", id},
                {"wallpaperId", id},
                {"error", errMsg},
                {"errorCode", errCode},
                {"errorMessage", errMsg}
            });
        });
    };
    if (!options.smokeTest) downloadManager_.SetCallbacks(std::move(dlCbs));

    monitorManager_.Refresh();
    desktopHost_.Initialize();

    if (!options_.smokeTest) {
        if (!mainWindow_.Create(
                options_.devUrl,
                [this](const std::string& msg) { OnUiMessage(msg); },
                [this]() { OnMainWindowCloseRequested(); })) {
            Logger::Error("Failed to create MainWindow.");
            return false;
        }
        mainWindow_.ApplyThemeBackdrop(settings_.theme);

        TrayCallbacks trayCbs;
        trayCbs.onOpenMainWindow = [this]() { mainWindow_.ShowAndRestore(); };
        trayCbs.onTogglePauseAll = [this]() {
            userPausedAll_ = !userPausedAll_;
            ApplyEffectivePauseState();
            EmitStateChanged();
        };
        trayCbs.onNextPlaylist = [this]() {
            std::string monId = monitorManager_.GetPrimaryMonitorId();
            if (auto wpId = playlistScheduler_.Advance(monId)) {
                std::string err;
                ApplyWallpaperToMonitor(monId, *wpId, err);
                if (!storage_.SavePlaylists(playlistScheduler_.GetPlaylists())) Logger::Warn("Playlist position was not saved.");
                EmitStateChanged();
            }
        };
        trayCbs.onExit = [this]() {
            Shutdown();
            PostQuitMessage(0);
        };
        trayCbs.isPausedQuery = [this]() { return userPausedAll_; };
        trayIcon_.Create(dispatcherHwnd_, std::move(trayCbs));

        WTSRegisterSessionNotification(dispatcherHwnd_, NOTIFY_FOR_THIS_SESSION);
        powerNotification_ = RegisterPowerSettingNotification(
            dispatcherHwnd_, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);
        OnActivityTick();
        // Restore previously active wallpapers if any
        const auto previousWallpapers = settings_.lastAppliedByMonitor;
        for (const auto& [monId, wpId] : previousWallpapers) {
            if (!wpId.empty() && FindLibraryItem(wpId) && monitorManager_.FindById(monId)) {
                std::string err;
                ApplyWallpaperToMonitor(monId, wpId, err, false, false);
            }
        }

        // Start 500ms foreground activity poll and 1000ms playlist scheduler timer
        SetTimer(dispatcherHwnd_, kTimerActivity, 500, nullptr);
        SetTimer(dispatcherHwnd_, kTimerPlaylist, 1000, nullptr);

        if (!options_.startMinimized || !trayIcon_.Available()) {
            mainWindow_.ShowAndRestore();
        }
    }

    initialized_ = true;
    Logger::Info("WallpaperEngine initialized. OS=" + GetWindowsBuildString() +
                 " DesktopMode=" + desktopHost_.GetModeString());
    return true;
}

void WallpaperEngine::ActivateMainWindow() {
    if (dispatcherHwnd_) {
        PostMessageW(dispatcherHwnd_, WM_WCC_ACTIVATE_UI, 0, 0);
    }
}

int WallpaperEngine::RunMessageLoop() {
    MSG msg{};
    BOOL status;
    while ((status = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (status < 0) Logger::Error("Windows message loop failed.");
    Shutdown();
    return status < 0 ? 1 : static_cast<int>(msg.wParam);
}

int WallpaperEngine::RunSmokeTest(const EngineOptions& options) {
    std::cout << "=== Rotating Black Engine Smoke Test ===" << std::endl;
    std::cout << "Version:      " << WALLPAPERCC_VERSION << std::endl;
    std::cout << "OS Build:     " << GetWindowsBuildString() << std::endl;
    std::cout << "Desktop Mode: " << desktopHost_.GetModeString() << std::endl;
    std::cout << "Data Dir:     " << WideToUtf8(storage_.DataDir().wstring()) << std::endl;

    const auto& monitors = monitorManager_.GetMonitors();
    std::cout << "Monitors:     " << monitors.size() << std::endl;
    for (const auto& m : monitors) {
        std::cout << "  - " << m.id << " (" << m.name << ") "
                  << m.width << "x" << m.height << " @(" << m.x << "," << m.y
                  << ") dpi=" << m.dpiScale << (m.isPrimary ? " [PRIMARY]" : "") << std::endl;
    }

    if (monitors.empty()) {
        std::cerr << "FAIL: No monitors detected." << std::endl;
        return 1;
    }

    const auto& primary = monitors.front();
    HWND hostHwnd = desktopHost_.CreateHostWindowForMonitor(primary);
    if (!hostHwnd || !IsWindow(hostHwnd)) {
        std::cerr << "FAIL: CreateHostWindowForMonitor failed." << std::endl;
        return 2;
    }

    // Verify desktop icons are NOT covered in Win11 RaisedDesktop mode:
    // GetWindow(defView, GW_HWNDNEXT) should be our hostHwnd (or hostHwnd sits after defView in Z-order).
    bool zOrderOk = true;
    if (desktopHost_.GetMode() == DesktopAttachMode::Win11RaisedDesktop && desktopHost_.GetDefViewHwnd()) {
        HWND cur = desktopHost_.GetDefViewHwnd();
        bool foundAfterDefView = false;
        while (cur) {
            cur = GetWindow(cur, GW_HWNDNEXT);
            if (cur == hostHwnd) {
                foundAfterDefView = true;
                break;
            }
        }
        zOrderOk = foundAfterDefView;
        std::cout << "Z-Order Check (behind SHELLDLL_DefView): " << (zOrderOk ? "PASS" : "WARN") << std::endl;
    }

    auto pumpMessages = [](int ms) {
        auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        MSG msg{};
        while (std::chrono::steady_clock::now() < end) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            Sleep(10);
        }
    };

    RendererConfig rcfg;
    rcfg.volume = 0.0f;
    rcfg.muted = true;
    rcfg.scaleMode = ScaleMode::Fill;
    rcfg.width = primary.width;
    rcfg.height = primary.height;
    rcfg.refreshRate = primary.refreshRate;

    int exitCode = 0;

    if (!options.testImagePath.empty()) {
        std::wstring imgW = Utf8ToWide(options.testImagePath);
        bool animated = DesktopHost::IsAnimatedImageFile(imgW);
        if (!animated) {
            // Test native IDesktopWallpaper static image path!
            desktopHost_.DestroyHostWindow(hostHwnd);
            hostHwnd = nullptr;
            bool ok = desktopHost_.SetStaticWallpaperForMonitor(primary, imgW, ScaleMode::Fill);
            std::cout << "Static IDesktopWallpaper (" << options.testImagePath << "): " << (ok ? "PASS" : "FAIL") << std::endl;
            if (ok) {
                if (options.holdMs > 0) pumpMessages(options.holdMs);
                if (!desktopHost_.RestoreOriginalStaticWallpaper(primary.id)) exitCode = 3;
            } else {
                exitCode = 3;
            }
            hostHwnd = desktopHost_.CreateHostWindowForMonitor(primary);
        } else {
            WallpaperItem item;
            item.id = "smoke-img";
            item.type = "image";
            item.localPath = WideToUtf8(std::filesystem::absolute(Utf8ToWide(options.testImagePath)).wstring());
            ImageRenderer r;
            bool ok = r.Start(hostHwnd, item, rcfg);
            for (int i = 0; ok && r.IsRunning() && !r.IsReady() && i < 150; ++i) pumpMessages(100);
            ok = ok && r.IsRunning() && r.IsReady();
            std::cout << "ImageRenderer Animated (" << options.testImagePath << "): " << (ok ? "PASS" : "FAIL") << std::endl;
            if (ok) {
                pumpMessages(options.holdMs > 0 ? options.holdMs : 600);
                r.Pause();
                pumpMessages(150);
                r.Resume();
                pumpMessages(200);
                r.Stop();
            } else {
                exitCode = 3;
            }
        }
    }

    if (!options.testVideoPath.empty()) {
        WallpaperItem item;
        item.id = "smoke-vid";
        item.type = "video";
        item.localPath = WideToUtf8(std::filesystem::absolute(Utf8ToWide(options.testVideoPath)).wstring());
        VideoRenderer r;
        bool ok = r.Start(hostHwnd, item, rcfg);
        for (int i = 0; ok && r.IsRunning() && !r.IsReady() && i < 150; ++i) pumpMessages(100);
        ok = ok && r.IsRunning() && r.IsReady();
        std::cout << "VideoRenderer (" << options.testVideoPath << "): " << (ok ? "PASS" : "FAIL") << std::endl;
        if (ok) {
            pumpMessages(options.holdMs > 0 ? options.holdMs : 1200);
            if (options.holdMs == 0) {
                r.Pause();
                pumpMessages(200);
                r.Resume();
                pumpMessages(400);
            }
            r.Stop();
        } else {
            exitCode = 4;
        }
    }

    if (!options.testWebDir.empty()) {
        WallpaperItem item;
        item.id = "smoke-web";
        item.type = "web";
        item.localPath = WideToUtf8(std::filesystem::absolute(Utf8ToWide(options.testWebDir)).wstring());
        item.entryFile = "index.html";
        WebRenderer r;
        bool ok = r.Start(hostHwnd, item, rcfg);
        for (int i = 0; ok && r.IsRunning() && !r.IsReady() && i < 150; ++i) pumpMessages(100);
        ok = ok && r.IsRunning() && r.IsReady();
        std::cout << "WebRenderer (" << options.testWebDir << "): " << (ok ? "PASS" : "FAIL") << std::endl;
        if (ok) {
            pumpMessages(1500);
            r.Pause();
            pumpMessages(200);
            r.Resume();
            pumpMessages(300);
            r.Stop();
        } else {
            exitCode = 5;
        }
    }

    if (!options.testDownloadStoreUrl.empty()) {
        std::cout << "--- Testing Range Resume + CNG SHA-256 + CacheManager ---" << std::endl;
        // 1. Test HASH_MISMATCH rejection & corrupt .part cleanup
        DownloadRequest badReq;
        badReq.id = "smoke-hash-bad";
        badReq.title = "Hash Mismatch Test";
        badReq.type = "web";
        badReq.downloadUrl = "/api/download/liquid-aurora";
        badReq.storeBaseUrl = options.testDownloadStoreUrl;
        badReq.clientId = settings_.clientId;
        badReq.sha256 = "0000000000000000000000000000000000000000000000000000000000000000";
        WallpaperItem dummyItem;
        std::string errCode, errMsg;
        bool okBad = downloadManager_.RunDownloadSyncForTest(badReq, dummyItem, errCode, errMsg);
        bool badPass = (!okBad && errCode == "HASH_MISMATCH");
        std::cout << "SHA-256 Mismatch Rejection: " << (badPass ? "PASS" : "FAIL")
                  << " (code=" << errCode << ")" << std::endl;
        if (!badPass) exitCode = 6;

        // 2. Test HTTP 206 Range Resume + Real SHA-256 + manifest.json
        // Pre-seed first 512 bytes of ocean-waves.mp4 if available locally to force Range: bytes=512-
        std::filesystem::path sampleMp4(L"samples/files/ocean-waves.mp4");
        std::error_code ec;
        std::string expectedSha;
        std::string shaErr;
        if (std::filesystem::exists(sampleMp4, ec) && ComputeFileSha256Hex(sampleMp4, expectedSha, shaErr)) {
            auto partPath = GetDownloadsCacheDir() / L"smoke-resume-test.part";
            std::ifstream src(sampleMp4, std::ios::in | std::ios::binary);
            std::ofstream dst(partPath, std::ios::out | std::ios::binary | std::ios::trunc);
            char chunk[512]{};
            src.read(chunk, sizeof(chunk));
            dst.write(chunk, src.gcount());
            dst.close();

            DownloadRequest goodReq;
            goodReq.id = "smoke-resume-test";
            goodReq.storeId = "ocean-waves";
            goodReq.version = 1;
            goodReq.title = "Resume Test";
            goodReq.type = "video";
            goodReq.fileName = "ocean-waves.mp4";
            goodReq.downloadUrl = "/api/download/ocean-waves";
            goodReq.thumbnailUrl = "/api/assets/ocean-waves.png";
            goodReq.storeBaseUrl = options.testDownloadStoreUrl;
            goodReq.clientId = settings_.clientId;
            goodReq.sha256 = expectedSha;

            std::ofstream metadata(GetDownloadsCacheDir() / L"smoke-resume-test.meta.json", std::ios::binary);
            metadata << json{{"wallpaperId", goodReq.id}, {"downloadUrl", ResolveUrl(goodReq.storeBaseUrl, goodReq.downloadUrl)},
                             {"version", goodReq.version}, {"sha256", expectedSha}, {"totalBytes", goodReq.fileSize}};
            metadata.close();
            WallpaperItem goodItem;
            errCode.clear(); errMsg.clear();
            bool okGood = downloadManager_.RunDownloadSyncForTest(goodReq, goodItem, errCode, errMsg);
            bool manifestOk = std::filesystem::exists(GetWallpapersDir() / L"smoke-resume-test" / L"manifest.json", ec);
            bool resumePass = okGood && goodItem.sha256 == expectedSha && manifestOk;
            std::cout << "Range 206 Resume + CNG SHA-256 + Manifest: " << (resumePass ? "PASS" : "FAIL")
                      << " (sha=" << goodItem.sha256.substr(0, 12) << "...)" << std::endl;
            if (!resumePass) exitCode = 7;

            // Test CacheManager stats & clearCache
            auto statsBefore = cacheManager_.GetStats(settings_.clientId, static_cast<int>(library_.size()));
            auto statsAfter = cacheManager_.ClearCache("all_cache", {}, settings_.clientId, static_cast<int>(library_.size()));
            bool cachePass = (statsBefore.freeDiskBytes > 0 && statsAfter.tempDownloadsBytes == 0 && statsAfter.thumbnailsBytes == 0);
            std::cout << "CacheManager GetStats/ClearCache: " << (cachePass ? "PASS" : "FAIL")
                      << " (freeDiskGB=" << (statsAfter.freeDiskBytes / (1024LL * 1024 * 1024)) << ")" << std::endl;
            if (!cachePass) exitCode = 8;

            // Clean up smoke test wallpaper folder
            std::filesystem::remove_all(GetWallpapersDir() / L"smoke-resume-test", ec);
        } else {
            std::cerr << "Missing resume fixture: samples/files/ocean-waves.mp4" << std::endl;
            exitCode = 7;
        }
    }

    if (!options.testPublicUrl.empty()) {
        std::string lowerUrl = ToLowerAscii(options.testPublicUrl);
        bool isImageUrl = (lowerUrl.find("images.unsplash.com") != std::string::npos ||
                           lowerUrl.find(".jpg") != std::string::npos ||
                           lowerUrl.find(".jpeg") != std::string::npos ||
                           lowerUrl.find(".png") != std::string::npos ||
                           lowerUrl.find(".webp") != std::string::npos);
        std::cout << "--- Testing Public HTTPS Download (" << (isImageUrl ? "Image" : "Video") << ") ---" << std::endl;
        DownloadRequest pubReq;
        pubReq.id = "smoke-public-https";
        pubReq.storeId = "smoke-public-https";
        pubReq.version = 1;
        pubReq.title = "Public HTTPS Test";
        pubReq.type = isImageUrl ? "image" : "video";
        pubReq.fileName = isImageUrl ? "public-test.jpg" : "public-test.mp4";
        pubReq.downloadUrl = options.testPublicUrl;
        pubReq.storeBaseUrl = "";
        pubReq.clientId = settings_.clientId;
        pubReq.sha256 = ""; // Empty sha256: must compute locally and NEVER false-positive HASH_MISMATCH

        WallpaperItem pubItem;
        std::string errCode, errMsg;
        bool okPub = downloadManager_.RunDownloadSyncForTest(pubReq, pubItem, errCode, errMsg);
        std::error_code ec;
        bool manifestOk = std::filesystem::exists(GetWallpapersDir() / L"smoke-public-https" / L"manifest.json", ec);
        bool dlPass = okPub && !pubItem.sha256.empty() && pubItem.fileSize > 1024 && manifestOk;
        std::cout << "Public HTTPS Download: " << (dlPass ? "PASS" : "FAIL")
                  << " (bytes=" << pubItem.fileSize << ", sha=" << pubItem.sha256.substr(0, 12)
                  << ", err=" << errCode << ")" << std::endl;
        if (!dlPass) {
            exitCode = 9;
        } else if (isImageUrl) {
            ImageRenderer ir;
            bool iOk = ir.Start(hostHwnd, pubItem, rcfg);
            std::cout << "Public HTTPS ImageRenderer Mount: " << (iOk ? "PASS" : "FAIL") << std::endl;
            if (iOk) {
                pumpMessages(400);
                ir.SetScaleMode(ScaleMode::Fit);
                pumpMessages(200);
                ir.SetScaleMode(ScaleMode::Stretch);
                pumpMessages(200);
                ir.SetScaleMode(ScaleMode::Fill);
                pumpMessages(200);
                ir.Stop();
            } else {
                exitCode = 10;
            }
        } else {
            VideoRenderer vr;
            bool vOk = vr.Start(hostHwnd, pubItem, rcfg);
            std::cout << "Public HTTPS VideoRenderer Mount: " << (vOk ? "PASS" : "FAIL") << std::endl;
            if (vOk) {
                pumpMessages(1200);
                vr.Stop();
            } else {
                exitCode = 10;
            }
        }
        std::filesystem::remove_all(GetWallpapersDir() / L"smoke-public-https", ec);
    }

    desktopHost_.DestroyHostWindow(hostHwnd);
    desktopHost_.RefreshDesktop();
    std::cout << "Desktop Cleanup & Refresh: PASS" << std::endl;
    std::cout << "=== Smoke Test Complete (exit=" << exitCode << ") ===" << std::endl;
    Shutdown();
    return exitCode;
}

void WallpaperEngine::Shutdown() {
    if (shuttingDown_) return;
    shuttingDown_ = true;
    update_.Shutdown();

    Logger::Info("WallpaperEngine shutting down cleanly...");

    if (dispatcherHwnd_) {
        KillTimer(dispatcherHwnd_, kTimerActivity);
        KillTimer(dispatcherHwnd_, kTimerPlaylist);
        KillTimer(dispatcherHwnd_, kTimerPlayback);
        WTSUnRegisterSessionNotification(dispatcherHwnd_);
        if (powerNotification_) UnregisterPowerSettingNotification(powerNotification_);
    }

    downloadManager_.Shutdown();
    // Commit finished downloads even when the window closed before their posted callbacks ran.
    DrainUiTasks();
    StopAllSessions(true);
    trayIcon_.Destroy();
    mainWindow_.Destroy();
    WebRenderer::ReleaseSharedEnvironment();

    if (dispatcherHwnd_ && IsWindow(dispatcherHwnd_)) {
        DestroyWindow(dispatcherHwnd_);
        dispatcherHwnd_ = nullptr;
    }

    if (mediaStarted_) MFShutdown();
    Logger::Info("WallpaperEngine shutdown complete.");
}

void WallpaperEngine::PostUiTask(std::function<void()> task) {
    {
        std::lock_guard<std::mutex> lock(taskMutex_);
        const bool posted = !taskQueue_.empty();
        taskQueue_.push(std::move(task));
        if (posted) return;
    }
    if (dispatcherHwnd_) {
        PostMessageW(dispatcherHwnd_, WM_WCC_RUN_TASKS, 0, 0);
    }
}

void WallpaperEngine::DrainUiTasks() {
    std::queue<std::function<void()>> local;
    {
        std::lock_guard<std::mutex> lock(taskMutex_);
        std::swap(local, taskQueue_);
    }
    while (!local.empty()) {
        auto fn = std::move(local.front());
        local.pop();
        try { if (fn) fn(); }
        catch (const std::exception& ex) {
            Logger::Error(std::string("Background task failed: ") + ex.what());
            EmitToast("error", "后台任务处理失败，请重试");
        }
    }
}

LRESULT CALLBACK WallpaperEngine::DispatcherWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WallpaperEngine* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<WallpaperEngine*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->dispatcherHwnd_ = hwnd;
    } else {
        self = reinterpret_cast<WallpaperEngine*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleDispatcherMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT WallpaperEngine::HandleDispatcherMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (shuttingDown_) return DefWindowProcW(dispatcherHwnd_, msg, wParam, lParam);
    if (msgTaskbarCreated_ != 0 && msg == msgTaskbarCreated_) {
        Logger::Info("TaskbarCreated received (explorer.exe restarted); re-attaching tray & wallpapers...");
        trayIcon_.RecreateAfterExplorerRestart();
        if (!trayIcon_.Available() && !mainWindow_.IsVisible()) mainWindow_.ShowAndRestore();
        HandleDisplayOrExplorerChange();
        return 0;
    }

    if (trayIcon_.HandleMessage(msg, wParam, lParam)) {
        return 0;
    }

    switch (msg) {
        case WM_WCC_RUN_TASKS:
            DrainUiTasks();
            return 0;
        case WM_WCC_ACTIVATE_UI:
            mainWindow_.ShowAndRestore();
            return 0;
        case WM_TIMER:
            if (wParam == kTimerActivity) {
                OnActivityTick();
            } else if (wParam == kTimerPlayback) {
                OnPlaybackTick();
            } else if (wParam == kTimerPlaylist) {
                OnPlaylistTick();
            }
            return 0;
        case WM_WTSSESSION_CHANGE:
            if (wParam == WTS_SESSION_LOCK || wParam == WTS_SESSION_UNLOCK) {
                locked_ = wParam == WTS_SESSION_LOCK;
                OnActivityTick();
            }
            return 0;
        case WM_POWERBROADCAST:
            if (wParam == PBT_POWERSETTINGCHANGE && lParam) {
                auto* power = reinterpret_cast<POWERBROADCAST_SETTING*>(lParam);
                if (IsEqualGUID(power->PowerSetting, GUID_CONSOLE_DISPLAY_STATE) && power->DataLength >= sizeof(DWORD)) {
                    displayOff_ = power->Data[0] == 0;
                    OnActivityTick();
                }
            }
            return TRUE;
        case WM_DISPLAYCHANGE:
            Logger::Info("WM_DISPLAYCHANGE received; refreshing monitors & re-attaching wallpapers...");
            HandleDisplayOrExplorerChange();
            return 0;
        case WM_ENDSESSION:
        case WM_QUERYENDSESSION:
            if (msg == WM_ENDSESSION && wParam) {
                Shutdown();
            }
            return TRUE;
        default:
            break;
    }
    return DefWindowProcW(dispatcherHwnd_, msg, wParam, lParam);
}

void WallpaperEngine::OnMainWindowCloseRequested() {
    if (settings_.minimizeToTray && trayIcon_.Available()) {
        mainWindow_.HideAndReclaimMemory();
    } else {
        Shutdown();
        PostQuitMessage(0);
    }
}

void WallpaperEngine::OnActivityTick() {
    auto state = activityMonitor_.Poll(settings_.pauseOnFullscreen, settings_.pauseOnMaximized);
    SYSTEM_POWER_STATUS power{};
    bool battery = settings_.pauseOnBattery && GetSystemPowerStatus(&power) && power.ACLineStatus == 0;
    bool global = locked_ || displayOff_ || battery;
    if (global) state.reason = locked_ ? "locked" : (displayOff_ ? "displayOff" : "battery");
    std::set<std::string> paused;
    if (!state.reason.empty()) {
        for (const auto& mon : monitorManager_.GetMonitors()) {
            if (global || !settings_.perDisplayPause || state.deviceName == mon.deviceName) paused.insert(mon.id);
        }
    }
    if (state.reason != autoPausedReason_ || paused != autoPaused_) {
        autoPausedReason_ = state.reason;
        autoPaused_ = std::move(paused);
        ApplyEffectivePauseState();
        EmitStateChanged();
    }
    std::vector<std::string> failed;
    for (const auto& [id, session] : sessions_) {
        if (!session.renderer->IsRunning()) failed.push_back(id);
    }
    for (const auto& id : failed) {
        auto current = sessions_.extract(id);
        current.mapped().renderer->Stop();
        desktopHost_.DestroyHostWindow(current.mapped().hostHwnd);
        monitorManager_.SetActiveWallpaper(id, "", false);
        EmitToast("error", "播放中断，请重新应用壁纸");
        UpdatePlaybackTimer();
        EmitStateChanged();
    }
}

void WallpaperEngine::CancelPending(const std::string& monitorId) {
    auto node = pending_.extract(monitorId);
    if (node.empty()) return;
    node.mapped().renderer->Stop();
    desktopHost_.DestroyHostWindow(node.mapped().hostHwnd);
    UpdatePlaybackTimer();
}

void WallpaperEngine::UpdatePlaybackTimer() {
    bool input = false;
    bool sound = false;
    for (const auto& [id, session] : sessions_) {
        if (session.renderer->TypeName() != "web" || EffectivePaused(id)) continue;
        input = true;
        sound |= session.audioReactive;
    }
    audio_.SetEnabled(sound && !shuttingDown_);
    if (!dispatcherHwnd_) return;
    if (!shuttingDown_ && (input || !pending_.empty())) {
        SetTimer(dispatcherHwnd_, kTimerPlayback, 33, nullptr);
    } else {
        KillTimer(dispatcherHwnd_, kTimerPlayback);
    }
}

void WallpaperEngine::RecordWallpaperUse(const std::string& wallpaperId) {
    auto& ids = settings_.recentWallpaperIds;
    std::erase(ids, wallpaperId);
    ids.insert(ids.begin(), wallpaperId);
    if (ids.size() > 50) ids.resize(50);
}

void WallpaperEngine::PersistPlaybackSettings() {
    if (!storage_.SaveSettings(settings_)) {
        Logger::Warn("Playback settings could not be saved");
        EmitToast("warning", "当前状态未能保存，重启后可能恢复旧设置，请检查磁盘空间和权限");
    }
}

void WallpaperEngine::OnPlaybackTick() {
    bool changed = false;
    for (auto it = pending_.begin(); it != pending_.end();) {
        auto current = it++;
        auto& candidate = current->second;
        const auto id = current->first;
        if (!candidate.renderer->IsRunning() || GetTickCount64() - candidate.started > 15000 ||
            !IsWindow(candidate.hostHwnd) || !monitorManager_.FindById(id)) {
            CancelPending(id);
            EmitToast("error", "新壁纸加载失败或超时，已取消切换");
            changed = true;
            continue;
        }
        if (!candidate.renderer->IsReady()) continue;
        if (!desktopHost_.IsHostInDesktopLayer(candidate.hostHwnd)) {
            CancelPending(id);
            EmitToast("error", "桌面图层已变化，壁纸未切换，请重试");
            changed = true;
            continue;
        }

        auto session = std::move(candidate);
        pending_.erase(current);
        if (staticActiveByMonitor_.contains(id)) RestoreStaticBackground(id);
        StopMonitorSession(id);
        if (EffectivePaused(id)) session.renderer->Pause();
        session.renderer->SetVolume(settings_.volume / 100.f);
        session.renderer->SetMuted(settings_.muted);
        session.renderer->SetScaleMode(ScaleModeFromString(settings_.scaleMode));
        session.renderer->SetFpsLimit(settings_.fpsLimit);
        monitorManager_.SetActiveWallpaper(id, session.wallpaperId, EffectivePaused(id));
        settings_.lastAppliedByMonitor[id] = session.wallpaperId;
        if (session.recordUse) RecordWallpaperUse(session.wallpaperId);
        sessions_[id] = std::move(session);
        changed = true;
    }
    if (changed) {
        PersistPlaybackSettings();
        UpdatePlaybackTimer();
        EmitStateChanged();
    }

    POINT pt{};
    const bool pressed = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    const bool click = pressed && !pointerDown_;
    pointerDown_ = pressed;
    bool sendPointer = GetCursorPos(&pt) && (click || pt.x != previousPointer_.x || pt.y != previousPointer_.y);
    if (sendPointer) {
        previousPointer_ = pt;
        HWND root = GetAncestor(WindowFromPoint(pt), GA_ROOT);
        wchar_t name[64]{};
        GetClassNameW(root, name, 64);
        sendPointer = wcscmp(name, L"Progman") == 0 || wcscmp(name, L"WorkerW") == 0;
    }
    for (const auto& [id, session] : sessions_) {
        auto* web = dynamic_cast<WebRenderer*>(session.renderer.get());
        if (!web || web->IsPaused()) continue;
        if (session.audioReactive) {
            web->SendInput(json{{"type", "spectrum"}, {"bands", audio_.Snapshot()}});
        }
        if (!sendPointer) continue;
        RECT bounds{};
        if (!GetWindowRect(session.hostHwnd, &bounds) || !PtInRect(&bounds, pt)) continue;
        web->SendInput(json{
            {"type", "pointer"}, {"click", click},
            {"x", double(pt.x - bounds.left) / (bounds.right - bounds.left)},
            {"y", double(pt.y - bounds.top) / (bounds.bottom - bounds.top)}
        });
    }
}

void WallpaperEngine::OnPlaylistTick() {
    if (userPausedAll_) return;
    auto excluded = autoPaused_;
    for (const auto& [id, _] : pending_) excluded.insert(id);
    for (const auto& [id, _] : playlistScheduler_.GetPlaylists()) {
        if (!monitorManager_.FindById(id)) excluded.insert(id);
    }
    auto due = playlistScheduler_.Tick(excluded);
    if (due.empty()) return;

    bool changed = false;
    for (const auto& [monId, wpId] : due) {
        std::string err;
        const auto monitor = monitorManager_.FindById(monId);
        if (!monitor || pending_.contains(monId) || monitor->activeWallpaperId == wpId) continue;
        if (ApplyWallpaperToMonitor(monId, wpId, err)) {
            changed = true;
        }
    }
    if (changed) {
        if (!storage_.SavePlaylists(playlistScheduler_.GetPlaylists())) EmitToast("warning", "轮播进度未保存，请检查磁盘空间和权限");
        EmitStateChanged();
    }
}

void WallpaperEngine::HandleDisplayOrExplorerChange() {
    monitorManager_.Refresh();
    desktopHost_.Initialize();

    std::vector<std::string> staleMonitors;
    std::map<std::string, std::string> restart;
    for (const auto& [id, session] : pending_) restart[id] = session.wallpaperId;
    while (!pending_.empty()) CancelPending(pending_.begin()->first);
    for (auto& [monId, session] : sessions_) {
        auto monOpt = monitorManager_.FindById(monId);
        if (!monOpt) {
            staleMonitors.push_back(monId);
            continue;
        }
        if (session.hostHwnd && IsWindow(session.hostHwnd) &&
            desktopHost_.ReattachHostWindow(session.hostHwnd, *monOpt)) {
            if (session.renderer) {
                session.renderer->Resize(monOpt->width, monOpt->height);
            }
        } else {
            staleMonitors.push_back(monId);
        }
    }
    for (const auto& [id, wallpaper] : staticActiveByMonitor_) {
        if (!monitorManager_.FindById(id)) staleMonitors.push_back(id);
    }
    for (const auto& id : staleMonitors) StopMonitorSession(id);
    OnActivityTick();
    for (const auto& monitor : monitorManager_.GetMonitors()) {
        const auto& id = monitor.id;
        if (!restart.contains(id) && !sessions_.contains(id) && !staticActiveByMonitor_.contains(id) &&
            settings_.lastAppliedByMonitor.contains(id)) {
            restart[id] = settings_.lastAppliedByMonitor.at(id);
        }
        if (restart.contains(id)) {
            std::string error;
            if (!ApplyWallpaperToMonitor(id, restart.at(id), error, false, false)) Logger::Warn(error);
        }
    }
    UpdatePlaybackTimer();
    EmitStateChanged();
}

void WallpaperEngine::ApplyEffectivePauseState() {
    for (auto& [monId, session] : sessions_) {
        bool shouldPause = EffectivePaused(monId);
        if (session.renderer && session.renderer->IsPaused() != shouldPause) {
            if (shouldPause) session.renderer->Pause();
            else session.renderer->Resume();
        }
        monitorManager_.SetPaused(monId, shouldPause);
    }
    UpdatePlaybackTimer();
}

bool WallpaperEngine::ApplyWallpaperToMonitor(const std::string& monitorId,
                                              const std::string& wallpaperId,
                                              std::string& outError, bool reload, bool recordUse) {
    const WallpaperItem* item = FindLibraryItem(wallpaperId);
    if (!item) {
        outError = "未在本地壁纸库中找到壁纸: " + wallpaperId;
        return false;
    }

    auto monOpt = monitorManager_.FindById(monitorId);
    if (!monOpt) {
        outError = "未找到目标显示器: " + monitorId;
        return false;
    }

    if (auto inFlight = pending_.find(monitorId); inFlight != pending_.end() &&
        !reload && inFlight->second.wallpaperId == wallpaperId) {
        inFlight->second.recordUse |= recordUse;
        return true;
    }
    auto playing = sessions_.find(monitorId);
    if (!reload && playing != sessions_.end() && playing->second.wallpaperId == wallpaperId &&
        playing->second.renderer->IsRunning() && desktopHost_.IsHostInDesktopLayer(playing->second.hostHwnd)) {
        CancelPending(monitorId);
        if (recordUse) {
            RecordWallpaperUse(wallpaperId);
            PersistPlaybackSettings();
        }
        return true;
    }
    std::error_code fileError;
    if (item->localPath.empty() || !std::filesystem::exists(Utf8ToWide(item->localPath), fileError)) {
        outError = "壁纸文件已移动或丢失，请重新导入或下载";
        return false;
    }
    CancelPending(monitorId);

    // Static single-frame image -> use native Windows IDesktopWallpaper COM API!
    // Gives crystal-sharp native 4K wallpaper behind desktop icons with 0% CPU/GPU usage.
    if (item->type == "image") {
        std::wstring imgW = Utf8ToWide(item->localPath);
        if (DetectImageResolution(imgW).empty()) {
            outError = "图片无法解码，请检查文件是否完整或格式是否受支持";
            return false;
        }
        if (!DesktopHost::IsAnimatedImageFile(imgW)) {
            StaticWallpaperBackup backup;
            if (auto it = settings_.staticBackups.find(monitorId); it != settings_.staticBackups.end()) backup = it->second;
            if (!desktopHost_.SetStaticWallpaperForMonitor(*monOpt, imgW, ScaleModeFromString(settings_.scaleMode), &backup)) {
                outError = "设置 Windows 静态桌面壁纸失败: " + item->localPath;
                return false;
            }
            StopMonitorSession(monitorId);
            settings_.staticBackups[monitorId] = std::move(backup);
            staticActiveByMonitor_[monitorId] = wallpaperId;
            monitorManager_.SetActiveWallpaper(monitorId, wallpaperId, false);
            settings_.lastAppliedByMonitor[monitorId] = wallpaperId;
            if (recordUse) RecordWallpaperUse(wallpaperId);
            PersistPlaybackSettings();
            return true;
        }
    }

    HWND hostHwnd = desktopHost_.CreateHostWindowForMonitor(
        *monOpt, playing != sessions_.end() ? playing->second.hostHwnd : nullptr);
    if (!hostHwnd) {
        outError = "创建桌面宿主窗口失败";
        return false;
    }

    std::unique_ptr<IWallpaperRenderer> renderer;
    if (item->type == "video") {
        renderer = std::make_unique<VideoRenderer>();
    } else if (item->type == "web") {
        renderer = std::make_unique<WebRenderer>();
    } else {
        renderer = std::make_unique<ImageRenderer>();
    }

    RendererConfig rcfg;
    rcfg.volume = static_cast<float>(settings_.volume) / 100.0f;
    rcfg.muted = true; // Unmute only after the replacement presents its first frame.
    rcfg.fpsLimit = settings_.fpsLimit;
    rcfg.scaleMode = ScaleModeFromString(settings_.scaleMode);
    rcfg.width = monOpt->width;
    rcfg.height = monOpt->height;
    rcfg.refreshRate = monOpt->refreshRate;

    bool started = false;
    try { started = renderer->Start(hostHwnd, *item, rcfg); }
    catch (const std::exception& ex) {
        Logger::Error(std::string("Renderer initialization failed: ") + ex.what());
    }
    if (!started) {
        renderer->Stop();
        desktopHost_.DestroyHostWindow(hostHwnd);
        outError = "壁纸加载失败，请检查文件格式、解码器和可用内存";
        return false;
    }

    MonitorSession session;
    session.monitorId = monitorId;
    session.wallpaperId = wallpaperId;
    session.recordUse = recordUse;
    session.hostHwnd = hostHwnd;
    session.renderer = std::move(renderer);
    session.started = GetTickCount64();
    session.audioReactive = item->studio && item->audioReactive;
    pending_[monitorId] = std::move(session);
    UpdatePlaybackTimer();
    return true;
}

void WallpaperEngine::RestoreStaticBackground(const std::string& id) {
    if (desktopHost_.RestoreOriginalStaticWallpaper(id)) settings_.staticBackups.erase(id);
    else EmitToast("warning", "未能恢复原始背景，请确认屏幕已连接且原图片仍存在");
}

void WallpaperEngine::StopMonitorSession(const std::string& monitorId, bool cancelPending) {
    if (cancelPending) CancelPending(monitorId);
    auto it = sessions_.find(monitorId);
    if (it != sessions_.end()) {
        if (it->second.renderer) {
            it->second.renderer->Stop();
            it->second.renderer.reset();
        }
        if (it->second.hostHwnd) {
            desktopHost_.DestroyHostWindow(it->second.hostHwnd);
            it->second.hostHwnd = nullptr;
        }
        sessions_.erase(it);
    }
    auto sit = staticActiveByMonitor_.find(monitorId);
    if (sit != staticActiveByMonitor_.end()) {
        staticActiveByMonitor_.erase(sit);
    }
    monitorManager_.SetActiveWallpaper(monitorId, "", false);
    UpdatePlaybackTimer();
}

void WallpaperEngine::StopAllSessions(bool refreshDesktop) {
    std::vector<std::string> ids;
    while (!pending_.empty()) CancelPending(pending_.begin()->first);
    for (const auto& [monId, _] : sessions_) ids.push_back(monId);
    for (const auto& [monId, _] : staticActiveByMonitor_) ids.push_back(monId);
    for (const auto& id : ids) StopMonitorSession(id);
    if (refreshDesktop) {
        desktopHost_.RefreshDesktop();
    }
}

const WallpaperItem* WallpaperEngine::FindLibraryItem(const std::string& id) const {
    for (const auto& item : library_) {
        if (item.id == id) return &item;
    }
    return nullptr;
}

WallpaperItem* WallpaperEngine::FindLibraryItemMutable(const std::string& id) {
    for (auto& item : library_) {
        if (item.id == id) return &item;
    }
    return nullptr;
}

AppInfo WallpaperEngine::BuildAppInfo() const {
    AppInfo info;
    info.version = WALLPAPERCC_VERSION;
    info.osBuild = GetWindowsBuildString();
    info.desktopMode = desktopHost_.GetModeString();
    info.installDir = WideToUtf8(GetExecutableDir().wstring());
    info.dataNotice = DataLocationNotice();
    info.dataDir = WideToUtf8(storage_.DataDir().wstring());
    if (auto primaryOpt = monitorManager_.FindById(monitorManager_.GetPrimaryMonitorId())) {
        info.refreshRate = primaryOpt->refreshRate;
    } else if (!monitorManager_.GetMonitors().empty()) {
        info.refreshRate = monitorManager_.GetMonitors().front().refreshRate;
    }
    for (const auto& [monId, session] : sessions_) {
        ActiveRendererInfo ri;
        ri.monitorId = monId;
        ri.wallpaperId = session.wallpaperId;
        if (session.renderer) {
            ri.type = session.renderer->TypeName();
            if (ri.type == "video") ri.renderer = "Media Foundation + D3D11";
            else if (ri.type == "web") ri.renderer = "WebView2 Compositor";
            else ri.renderer = "WIC + Direct2D";
            ri.state = session.renderer->IsPaused() ? "paused" : "running";
        } else {
            ri.type = "unknown";
            ri.renderer = "None";
            ri.state = "stopped";
        }
        info.activeRenderers.push_back(std::move(ri));
    }
    for (const auto& [monId, wpId] : staticActiveByMonitor_) {
        ActiveRendererInfo ri;
        ri.monitorId = monId;
        ri.wallpaperId = wpId;
        ri.type = "image";
        ri.renderer = "Windows IDesktopWallpaper (Native 4K)";
        ri.state = "running";
        info.activeRenderers.push_back(std::move(ri));
    }
    info.pausedAll = userPausedAll_;
    info.autoPausedReason = autoPausedReason_;
    return info;
}

json WallpaperEngine::BuildMonitorsJson() const {
    json arr = json::array();
    for (const auto& m : monitorManager_.GetMonitors()) {
        arr.push_back(m.ToJson());
    }
    return arr;
}

json WallpaperEngine::BuildLibraryJson() const {
    json arr = json::array();
    for (const auto& item : library_) {
        arr.push_back(item.ToJson());
    }
    return arr;
}

json WallpaperEngine::BuildPlaylistsJson() const {
    json obj = json::object();
    for (const auto& [k, cfg] : playlistScheduler_.GetPlaylists()) {
        obj[k] = cfg.ToJson();
    }
    return obj;
}

json WallpaperEngine::BuildDownloadTasksJson() const {
    json arr = json::array();
    for (const auto& t : downloadManager_.GetTasks()) {
        arr.push_back(t.ToJson());
    }
    return arr;
}

void WallpaperEngine::SendResponse(const std::string& id, bool ok, const json& data, const std::string& error) {
    json resp = {
        {"type", "response"},
        {"id", id},
        {"ok", ok},
        {"data", data},
        {"error", error}
    };
    mainWindow_.PostJsonMessage(resp.dump());
}

void WallpaperEngine::EmitEvent(const std::string& eventName, const json& payload) {
    if (shuttingDown_ || !mainWindow_.IsVisible()) return;
    json ev = {
        {"type", "event"},
        {"event", eventName},
        {"payload", payload}
    };
    mainWindow_.PostJsonMessage(ev.dump());
}

void WallpaperEngine::EmitStateChanged() {
    if (shuttingDown_ || !mainWindow_.IsVisible()) return;
    EmitEvent("stateChanged", json{
        {"recentWallpaperIds", settings_.recentWallpaperIds},
        {"monitors", BuildMonitorsJson()},
        {"pausedAll", userPausedAll_},
        {"appInfo", BuildAppInfo().ToJson()},
        {"settings", settings_.ToJson()},
        {"playlists", BuildPlaylistsJson()}
    });
}

void WallpaperEngine::EmitLibraryChanged() {
    if (shuttingDown_ || !mainWindow_.IsVisible()) return;
    EmitEvent("libraryChanged", json{
        {"library", BuildLibraryJson()}
    });
}

void WallpaperEngine::EmitToast(const std::string& level, const std::string& message) {
    EmitEvent("toast", json{
        {"level", level},
        {"message", message}
    });
}

void WallpaperEngine::OnUiMessage(const std::string& rawJson) {
    std::string reqId;
    try {
        json msg = json::parse(rawJson);
        if (msg.is_string()) {
            // In case WebView2 double-encoded a stringified JSON payload
            msg = json::parse(msg.get<std::string>());
        }
        reqId = msg.value("id", "");
        std::string action = msg.value("action", "");
        json payload = msg.contains("payload") && msg["payload"].is_object()
            ? msg["payload"]
            : json::object();

        std::string err;
        json data = DispatchAction(action, payload, err);
        if (!err.empty()) {
            SendResponse(reqId, false, nullptr, err);
        } else {
            SendResponse(reqId, true, data, "");
        }
    } catch (const std::exception& ex) {
        Logger::Error("Could not process a control panel request.");
        if (dynamic_cast<const json::exception*>(&ex)) {
            SendResponse(reqId, false, nullptr, "请求数据格式错误，请刷新后重试");
        } else if (dynamic_cast<const std::filesystem::filesystem_error*>(&ex)) {
            SendResponse(reqId, false, nullptr, "文件操作失败，请检查路径、磁盘空间和权限");
        } else {
            SendResponse(reqId, false, nullptr, ex.what());
        }
    }
}

json WallpaperEngine::DispatchAction(const std::string& action, const json& payload, std::string& outError) {
    if (action == "getInitState") {
        monitorManager_.Refresh();
        return json{
            {"recentWallpaperIds", settings_.recentWallpaperIds},
            {"monitors", BuildMonitorsJson()},
            {"library", BuildLibraryJson()},
            {"settings", settings_.ToJson()},
            {"playlists", BuildPlaylistsJson()},
            {"appInfo", BuildAppInfo().ToJson()},
            {"pausedAll", userPausedAll_},
            {"downloadTasks", BuildDownloadTasksJson()}
        };
    }

    if (action == "getMonitors") {
        monitorManager_.Refresh();
        return json{{"monitors", BuildMonitorsJson()}};
    }

    if (action == "getLibrary") {
        return json{{"library", BuildLibraryJson()}};
    }

    if (action == "clearRecent") {
        auto next = settings_;
        next.recentWallpaperIds.clear();
        if (!storage_.SaveSettings(next)) {
            outError = "使用记录未能清空，请检查磁盘空间和权限";
            return nullptr;
        }
        settings_ = std::move(next);
        EmitStateChanged();
        return json{{"recentWallpaperIds", settings_.recentWallpaperIds}};
    }

    if (action == "applyWallpaper") {
        std::string wpId = payload.value("wallpaperId", payload.value("id", ""));
        std::string monId = payload.value("monitorId", "");
        if (wpId.empty()) {
            outError = "缺少 wallpaperId";
            return nullptr;
        }
        if (monId.empty()) {
            monId = monitorManager_.GetPrimaryMonitorId();
        }
        if (monId == "all") {
            bool anyOk = false;
            std::string lastErr;
            for (const auto& m : monitorManager_.GetMonitors()) {
                std::string err;
                if (ApplyWallpaperToMonitor(m.id, wpId, err)) anyOk = true;
                else lastErr = err;
            }
            if (anyOk && !lastErr.empty()) EmitToast("warning", "部分屏幕未能应用壁纸：" + lastErr);
            if (!anyOk) {
                if (lastErr.empty()) lastErr = "未找到可用显示器";
                outError = lastErr;
                return nullptr;
            }
        } else {
            if (!ApplyWallpaperToMonitor(monId, wpId, outError)) {
                return nullptr;
            }
        }
        EmitStateChanged();
        return json{
            {"monitors", BuildMonitorsJson()},
            {"appInfo", BuildAppInfo().ToJson()}
        };
    }

    if (action == "stopWallpaper") {
        std::string monId = payload.value("monitorId", "all");
        if (monId == "all" || monId.empty()) {
            StopAllSessions(true);
            if (desktopHost_.RestoreAllOriginalStaticWallpapers()) settings_.staticBackups.clear();
            else EmitToast("warning", "部分屏幕未能恢复原始背景");
            settings_.lastAppliedByMonitor.clear();
        } else {
            StopMonitorSession(monId);
            RestoreStaticBackground(monId);
            settings_.lastAppliedByMonitor.erase(monId);
            desktopHost_.RefreshDesktop();
        }
        PersistPlaybackSettings();
        EmitStateChanged();
        return json{
            {"monitors", BuildMonitorsJson()},
            {"appInfo", BuildAppInfo().ToJson()}
        };
    }

    if (action == "pauseAll") {
        bool paused = payload.value("paused", !userPausedAll_);
        userPausedAll_ = paused;
        ApplyEffectivePauseState();
        EmitStateChanged();
        return json{
            {"pausedAll", userPausedAll_},
            {"monitors", BuildMonitorsJson()},
            {"appInfo", BuildAppInfo().ToJson()}
        };
    }

    if (action == "downloadWallpaper") {
        const json& src = (payload.contains("item") && payload["item"].is_object())
            ? payload["item"]
            : payload;

        DownloadRequest req;
        req.id = src.value("id", GenerateId("store"));
        req.storeId = src.value("storeId", req.id);
        req.version = std::max(1, src.value("version", 1));
        req.sha256 = src.value("sha256", "");
        req.title = src.value("title", req.id);
        req.description = src.value("description", "");
        req.author = src.value("author", "官方商店");
        req.type = src.value("type", "web");
        req.category = src.value("category", "abstract");
        if (src.contains("tags") && src["tags"].is_array()) {
            for (const auto& t : src["tags"]) {
                if (t.is_string()) req.tags.push_back(t.get<std::string>());
            }
        }
        req.resolution = src.value("resolution", "");
        req.fileSize = src.value("fileSize", int64_t{0});
        req.downloadUrl = src.value("downloadUrl", "/api/download/" + req.id);
        req.thumbnailUrl = src.value("thumbnailUrl", "");
        req.packagedCoverKey = payload.value("packagedCoverKey", "");
        req.fileName = src.value("fileName", "");
        req.storeBaseUrl = settings_.storeBaseUrl;
        while (req.storeBaseUrl.ends_with('/')) req.storeBaseUrl.pop_back();
        const auto preferred = payload.value("preferredStore", "");
        if (IsOfficialStore(req.storeBaseUrl) && IsOfficialStore(preferred) &&
            req.downloadUrl == "/api/download/" + req.id) req.storeBaseUrl = preferred;
        req.clientId = settings_.clientId;
        req.autoApplyMonitorId = payload.value("autoApplyMonitorId", "");

        if (req.id.empty() || SanitizeId(req.id) != req.id || req.id.size() > 120 ||
            (req.type != "image" && req.type != "web" && req.type != "video") || req.fileSize < 0 ||
            req.downloadUrl.empty()) {
            outError = "商店壁纸信息不完整，请刷新目录";
            return nullptr;
        }
        for (const auto& entry : library_) {
            if (ToLowerAscii(SanitizeId(entry.id)) == ToLowerAscii(req.id) &&
                (entry.id != req.id || entry.source != "store")) {
                outError = "本地已有同名壁纸，无法覆盖";
                return nullptr;
            }
        }
        if (!downloadManager_.StartDownload(req)) {
            outError = "该壁纸正在下载队列中";
            return nullptr;
        }
        return json{
            {"id", req.id},
            {"wallpaperId", req.id},
            {"status", "started"},
            {"tasks", BuildDownloadTasksJson()}
        };
    }

    if (action == "cancelDownload") {
        std::string wpId = payload.value("wallpaperId", payload.value("id", ""));
        bool purgePart = payload.value("purgePart", false);
        if (wpId.empty()) {
            outError = "缺少 wallpaperId";
            return nullptr;
        }
        bool cancelled = downloadManager_.CancelDownload(wpId, purgePart);
        if (!cancelled) { outError = "下载已结束或已进入安装阶段，无法取消"; return nullptr; }
        return json{
            {"ok", true},
            {"cancelled", cancelled},
            {"wallpaperId", wpId},
            {"tasks", BuildDownloadTasksJson()}
        };
    }

    if (action == "retryDownload") {
        std::string wpId = payload.value("wallpaperId", payload.value("id", ""));
        if (wpId.empty()) {
            outError = "缺少 wallpaperId";
            return nullptr;
        }
        bool started = downloadManager_.RetryDownload(wpId);
        if (!started) {
            outError = "未找到可重试的下载任务记录: " + wpId;
            return nullptr;
        }
        return json{
            {"ok", true},
            {"started", true},
            {"wallpaperId", wpId},
            {"tasks", BuildDownloadTasksJson()}
        };
    }

    if (action == "getDownloadTasks") {
        return json{{"tasks", BuildDownloadTasksJson()}};
    }

    if (action == "getCacheStats") {
        auto stats = cacheManager_.GetStats(settings_.clientId, static_cast<int>(library_.size()));
        return stats.ToJson();
    }

    if (action == "clearCache") {
        std::string scope = payload.value("scope", "all_cache");
        if (scope != "temp" && scope != "thumbnails" && scope != "all_cache") {
            outError = "未知的缓存清理范围";
            return nullptr;
        }
        auto stats = cacheManager_.ClearCache(
            scope,
            downloadManager_.GetActiveSafeIds(),
            settings_.clientId,
            static_cast<int>(library_.size())
        );
        return stats.ToJson();
    }

    if (action == "removeWallpapers") return RemoveWallpapers(payload, outError);
    if (action == "deleteWallpaper") {
        const auto id = payload.value("wallpaperId", payload.value("id", ""));
        return RemoveWallpapers({{"wallpaperIds", json::array({id})}, {"deleteFiles", false}}, outError);
    }

    if (action == "toggleFavorite") {
        std::string wpId = payload.value("wallpaperId", payload.value("id", ""));
        auto* item = FindLibraryItemMutable(wpId);
        if (!item) {
            outError = "未找到壁纸: " + wpId;
            return nullptr;
        }
        item->favorite = !item->favorite;
        if (!storage_.SaveWallpaperLibrary(library_)) {
            item->favorite = !item->favorite;
            outError = "收藏未保存，请检查磁盘空间和目录权限";
            return nullptr;
        }
        EmitLibraryChanged();
        return json{
            {"item", item->ToJson()},
            {"library", BuildLibraryJson()}
        };
    }

    if (action == "pickLocalFile") {
        std::string type = payload.value("type", "video");
        auto res = FilePicker::Pick(mainWindow_.GetHwnd(), type);
        return json{
            {"cancelled", res.cancelled},
            {"canceled", res.cancelled},
            {"path", res.path},
            {"fileName", res.fileName}
        };
    }

    if (action == "loadScene") {
        const auto* item = FindLibraryItem(payload.value("id", ""));
        if (!item || !item->studio || item->source != "local" || item->id != SanitizeId(item->id)) {
            outError = "找不到本地创作工程";
            return nullptr;
        }
        auto path = GetWallpapersDir() / Utf8ToWide(item->id) / L"web" / L"index.html";
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff length = file.tellg();
        if (!file || length <= 0 || length > 48 * 1024 * 1024) {
            outError = "工程文件丢失或过大";
            return nullptr;
        }
        std::string html(static_cast<size_t>(length), '\0');
        file.seekg(0);
        if (!file.read(html.data(), static_cast<std::streamsize>(html.size()))) {
            outError = "无法读取工程";
            return nullptr;
        }
        return json{{"html", std::move(html)}};
    }

    if (action == "saveScene") {
        WallpaperItem item;
        item.id = GenerateId("scene");
        item.type = "web";
        item.studio = true;
        item.audioReactive = payload.value("audio", false);
        item.title = Trim(payload.value("title", ""));
        item.thumbnailUrl = payload.value("thumbnail", "");
        item.resolution = payload.value("resolution", "");
        item.source = "local";
        item.author = "我的创作";
        item.category = "abstract";
        item.tags = {"动态场景", "创作中心"};
        item.createdAt = CurrentIsoTimestamp();
        item.entryFile = "index.html";
        const auto& html = payload.at("html").get_ref<const std::string&>();
        if (item.title.empty() || item.title.size() > 300 || html.size() > 48 * 1024 * 1024 ||
            html.find("id=\"rb-project\"") == std::string::npos ||
            !item.thumbnailUrl.starts_with("data:image/jpeg;base64,") || item.thumbnailUrl.size() > 512 * 1024) {
            outError = "无效的工程数据或作品体积过大";
            return nullptr;
        }
        auto dir = GetWallpapersDir() / Utf8ToWide(item.id);
        auto web = dir / L"web";
        item.localPath = WideToUtf8(web.wstring());
        item.fileSize = static_cast<int64_t>(html.size());
        std::error_code ec;
        if (!std::filesystem::create_directory(dir, ec)) {
            outError = "无法创建作品目录";
            return nullptr;
        }
        std::filesystem::create_directory(web, ec);
        std::ofstream file(web / L"index.html", std::ios::binary);
        file.write(html.data(), static_cast<std::streamsize>(html.size()));
        file.close();
        if (!file) {
            std::filesystem::remove_all(dir, ec);
            outError = "写入作品失败，请检查剩余空间";
            return nullptr;
        }
        if (!RecordWebFiles(item, web)) {
            std::filesystem::remove_all(dir, ec);
            outError = "无法记录创作工程文件";
            return nullptr;
        }
        library_.push_back(item);
        if (!storage_.SaveWallpaperLibrary(library_)) {
            library_.pop_back();
            std::filesystem::remove_all(dir, ec);
            outError = "保存壁纸库失败";
            return nullptr;
        }
        EmitLibraryChanged();
        return json{{"item", item.ToJson()}};
    }

    if (action == "importLocalWallpaper") {
        std::string type = payload.value("type", "image");
        std::string sourcePathStr = payload.value("sourcePath", payload.value("path", ""));
        if (sourcePathStr.empty()) {
            outError = "请选择有效的本地文件或目录";
            return nullptr;
        }
        std::filesystem::path srcPath = Utf8ToWide(sourcePathStr);
        std::error_code ec;
        if (!std::filesystem::exists(srcPath, ec)) {
            outError = "路径不存在: " + sourcePathStr;
            return nullptr;
        }

        std::string id = GenerateId("local");
        std::filesystem::path managedDir = GetWallpapersDir() / Utf8ToWide(id);
        if (type != "web" && type != "video" && type != "image") {
            outError = "不支持的壁纸类型";
            return nullptr;
        }
        if (type != "web" && !std::filesystem::is_regular_file(srcPath, ec)) {
            outError = "请选择有效的图片或视频文件";
            return nullptr;
        }
        if (!std::filesystem::create_directory(managedDir, ec)) {
            outError = "无法创建壁纸目录，请检查磁盘空间和权限";
            return nullptr;
        }
        struct ImportGuard {
            std::filesystem::path dir;
            bool committed = false;
            ~ImportGuard() {
                std::error_code ignored;
                if (!committed) std::filesystem::remove_all(dir, ignored);
            }
        } guard{managedDir};

        WallpaperItem item;
        item.id = id;
        item.type = type;
        item.title = Trim(payload.value("title", ""));
        if (item.title.empty()) {
            item.title = WideToUtf8(srcPath.stem().wstring());
        }
        item.description = payload.value("description", "");
        item.author = payload.value("author", "本地导入");
        item.category = payload.value("category", "abstract");
        if (payload.contains("tags") && payload["tags"].is_array()) {
            for (const auto& t : payload["tags"]) {
                if (t.is_string()) item.tags.push_back(t.get<std::string>());
            }
        }
        item.source = "local";
        item.favorite = false;
        item.createdAt = CurrentIsoTimestamp();

        if (type == "web") {
            std::filesystem::path webSrcDir = std::filesystem::is_directory(srcPath, ec) ? srcPath : srcPath.parent_path();
            std::string entryFile = payload.value("entryFile", "");
            if (entryFile.empty()) {
                entryFile = std::filesystem::is_directory(srcPath, ec)
                    ? "index.html"
                    : WideToUtf8(srcPath.filename().wstring());
            }
            const auto entryPath = std::filesystem::path(Utf8ToWide(entryFile));
            if (entryPath.has_root_path() || std::find(entryPath.begin(), entryPath.end(), L"..") != entryPath.end() ||
                !std::filesystem::is_regular_file(webSrcDir / entryPath, ec)) {
                outError = "所选网页壁纸目录缺少入口文件: " + entryFile;
                return nullptr;
            }
            const auto relative = std::filesystem::relative(managedDir, webSrcDir, ec);
            if (ec || (!relative.empty() && *relative.begin() != L"..")) {
                outError = "请单独选择网页工程目录，避免将壁纸库复制到自身";
                return nullptr;
            }
            std::filesystem::path destWebDir = managedDir / L"web";
            std::filesystem::copy(webSrcDir, destWebDir,
                                  std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                outError = "复制网页工程失败，请检查文件权限和磁盘空间";
                return nullptr;
            }
            item.localPath = WideToUtf8(destWebDir.wstring());
            item.entryFile = entryFile;

            // Calculate directory size and detect optional thumbnail
            int64_t totalSz = 0;
            for (const auto& entry : std::filesystem::recursive_directory_iterator(Utf8ToWide(item.localPath), ec)) {
                if (entry.is_regular_file()) {
                    totalSz += static_cast<int64_t>(entry.file_size(ec));
                    std::string fn = ToLowerAscii(WideToUtf8(entry.path().filename().wstring()));
                    if (item.thumbnailPath.empty() &&
                        (fn == "preview.png" || fn == "preview.jpg" || fn == "thumb.png" || fn == "cover.png" || fn == "cover.jpg")) {
                        item.thumbnailPath = WideToUtf8(entry.path().wstring());
                        item.thumbnailUrl = LocalPathToDataUrl(entry.path());
                    }
                }
            }
            item.fileSize = totalSz;
            item.resolution = "自适应";
        } else if (type == "image") {
            std::filesystem::path destImg = managedDir / srcPath.filename();
            std::filesystem::copy_file(srcPath, destImg, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                outError = "复制图片失败，请检查文件权限和磁盘空间";
                return nullptr;
            }
            const auto& finalPath = destImg;
            item.localPath = WideToUtf8(finalPath.wstring());
            item.entryFile = WideToUtf8(finalPath.filename().wstring());
            item.fileSize = static_cast<int64_t>(std::filesystem::file_size(finalPath, ec));
            item.resolution = DetectImageResolution(finalPath);
            if (item.resolution.empty()) { outError = "无法读取图片，请检查格式和文件完整性"; return nullptr; }
            item.thumbnailPath = item.localPath;
            item.thumbnailUrl = LocalPathToDataUrl(finalPath);
        } else {
            // Video: keep original path to avoid duplicating huge video files
            item.localPath = WideToUtf8(srcPath.wstring());
            item.entryFile = WideToUtf8(srcPath.filename().wstring());
            item.fileSize = static_cast<int64_t>(std::filesystem::file_size(srcPath, ec));
            item.resolution = "HD Video";
        }

        if (item.fileSize <= 0) { outError = "文件为空或无法读取"; return nullptr; }
        if (type == "web") {
            if (!RecordWebFiles(item, managedDir / L"web")) {
                outError = "无法记录网页资源，请检查文件权限或链接";
                return nullptr;
            }
        } else {
            item.fileIdentity = WallpaperFileIdentity(Utf8ToWide(item.localPath));
        }
        library_.insert(library_.begin(), item);
        if (!storage_.SaveWallpaperLibrary(library_)) {
            library_.erase(library_.begin());
            outError = "未能保存壁纸库，请检查磁盘空间和权限";
            return nullptr;
        }
        guard.committed = true;
        EmitLibraryChanged();

        return json{
            {"item", item.ToJson()},
            {"library", BuildLibraryJson()}
        };
    }

    if (action == "saveSettings") {
        const json& src = (payload.contains("settings") && payload["settings"].is_object())
            ? payload["settings"]
            : payload;

        json merged = settings_.ToStorageJson();
        const auto allowed = settings_.ToJson();
        for (const auto& [key, value] : src.items()) {
            if (!allowed.contains(key)) continue;
            const auto& previous = allowed.at(key);
            if (value.type() != previous.type() &&
                !(previous.is_number_integer() && value.is_number_integer())) {
                outError = "设置值类型错误，请重新输入";
                return nullptr;
            }
            merged[key] = value;
        }
        const auto next = AppSettings::FromJson(merged);
        const auto previous = settings_;
        if (next.ToJson() == previous.ToJson()) return json{{"settings", previous.ToJson()}};
        const bool changeStartup = next.autoStart != previous.autoStart;
        if (changeStartup && (!AutoStart::SetEnabled(next.autoStart) || AutoStart::IsEnabled() != next.autoStart)) {
            outError = "开机启动设置未生效，请检查系统启动项权限";
            return nullptr;
        }
        if (!storage_.SaveSettings(next)) {
            if (changeStartup && !AutoStart::SetEnabled(previous.autoStart)) {
                settings_.autoStart = AutoStart::IsEnabled();
                EmitStateChanged();
                outError = "保存失败，开机启动项未能还原，请检查系统启动项";
            } else {
                outError = "无法写入设置，请检查磁盘空间和目录权限";
            }
            return nullptr;
        }
        settings_ = next;
        if (previous.theme != settings_.theme) mainWindow_.ApplyThemeBackdrop(settings_.theme);

        // Propagate live settings to all active renderers & static desktop position
        float vol01 = static_cast<float>(settings_.volume) / 100.0f;
        ScaleMode mode = ScaleModeFromString(settings_.scaleMode);
        for (auto& [_, session] : sessions_) {
            if (session.renderer) {
                if (previous.volume != settings_.volume) session.renderer->SetVolume(vol01);
                if (previous.muted != settings_.muted) session.renderer->SetMuted(settings_.muted);
                if (previous.scaleMode != settings_.scaleMode) session.renderer->SetScaleMode(mode);
                if (previous.fpsLimit != settings_.fpsLimit) session.renderer->SetFpsLimit(settings_.fpsLimit);
            }
        }
        if (previous.scaleMode != settings_.scaleMode && !staticActiveByMonitor_.empty()) {
            desktopHost_.SetStaticWallpaperPosition(mode);
        }

        // Re-evaluate auto-pause immediately in case pauseOnFullscreen/Maximized changed
        OnActivityTick();

        EmitStateChanged();
        return json{{"settings", settings_.ToJson()}};
    }

    if (action == "savePlaylist") {
        const json& src = (payload.contains("playlist") && payload["playlist"].is_object())
            ? payload["playlist"]
            : payload;
        PlaylistConfig cfg = PlaylistConfig::FromJson(src);
        if (cfg.monitorId.empty()) {
            cfg.monitorId = monitorManager_.GetPrimaryMonitorId();
        }
        std::set<std::string> ids;
        for (const auto& id : cfg.wallpaperIds) {
            if (!FindLibraryItem(id) || !ids.insert(id).second) {
                outError = "轮播列表包含已删除或重复的壁纸，请刷新后重试";
                return nullptr;
            }
        }
        if (cfg.wallpaperIds.empty()) cfg.enabled = false;
        auto next = playlistScheduler_.GetPlaylists();
        next[cfg.monitorId] = cfg;
        if (!storage_.SavePlaylists(next)) {
            outError = "保存轮播列表失败，请检查磁盘空间和目录权限";
            return nullptr;
        }
        playlistScheduler_.UpdatePlaylist(cfg);
        EmitStateChanged();
        return json{{"playlists", BuildPlaylistsJson()}};
    }

    if (action == "nextPlaylistWallpaper") {
        std::string monId = payload.value("monitorId", "");
        if (monId.empty()) monId = monitorManager_.GetPrimaryMonitorId();

        auto nextWp = playlistScheduler_.Advance(monId);
        if (!nextWp) {
            outError = "该显示器轮播列表为空";
            return nullptr;
        }
        if (!ApplyWallpaperToMonitor(monId, *nextWp, outError)) {
            return nullptr;
        }
        if (!storage_.SavePlaylists(playlistScheduler_.GetPlaylists())) EmitToast("warning", "轮播进度未保存，请检查磁盘空间和权限");
        EmitStateChanged();
        return json{
            {"monitorId", monId},
            {"wallpaperId", *nextWp},
            {"monitors", BuildMonitorsJson()}
        };
    }

    if (action == "getAppUpdateStatus") return update_.Status();
    if (action == "cancelAppUpdate") return update_.Cancel();
    if (action == "startAppUpdate" || action == "installAppUpdate") {
        if (shuttingDown_ || !options_.devUrl.empty() || options_.smokeTest) {
            outError = "此运行模式无法安装更新。"; return nullptr;
        }
        if (!downloadManager_.GetActiveSafeIds().empty()) {
            outError = "还有壁纸正在下载，请完成或取消后再更新。"; return nullptr;
        }
        if (action == "startAppUpdate") return update_.Start(payload, outError);
        if (!update_.Install(outError)) return nullptr;
        PostQuitMessage(0);
        return json{{"ok",true}};
    }

    if (action == "openExternalUrl") {
        const auto url = payload.value("url", std::string{});
        static const std::regex releaseUrl(
            R"(^https://rotating-black\.pages\.dev/downloads/RotatingBlack-v[0-9]{1,9}\.[0-9]{1,9}\.[0-9]{1,9}-Setup-x64\.exe$)");
        if (url.size() > 128 || !std::regex_match(url, releaseUrl)) {
            outError = "请使用 Rotating Black 官网的安装包地址";
            return nullptr;
        }
        const auto wide = Utf8ToWide(url);
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
            outError = "无法启动默认浏览器，请前往官网下载安装包";
            return nullptr;
        }
        return json{{"ok", true}};
    }

    if (action == "openDataFolder") {
        std::wstring dirW = storage_.DataDir().wstring();
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", dirW.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
            outError = "无法打开数据目录";
            return nullptr;
        }
        return json{{"path", WideToUtf8(dirW)}};
    }

    if (action == "windowAction") {
        std::string op = payload.value("action",
                         payload.value("op",
                         payload.value("command",
                         payload.value("type", ""))));
        mainWindow_.HandleWindowAction(op);
        return json{{"ok", true}};
    }

    outError = "未知 IPC action: " + action;
    return nullptr;
}

} // namespace wcc
