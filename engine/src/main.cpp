#include "core/WallpaperEngine.h"
#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <windows.h>
#include <shellapi.h>
#include <objbase.h>

#include <cstdio>
#include <iostream>
#include <string>

namespace {

void AttachConsoleIfNeeded() {
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* fp = nullptr;
        freopen_s(&fp, "CONOUT$", "w", stdout);
        freopen_s(&fp, "CONOUT$", "w", stderr);
    }
}

wcc::EngineOptions ParseArgs() {
    wcc::EngineOptions opts;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return opts;

    for (int i = 1; i < argc; ++i) {
        std::string arg = wcc::WideToUtf8(argv[i]);
        if (arg == "--minimized") {
            opts.startMinimized = true;
        } else if (arg == "--smoke-test" || arg == "--headless-test") {
            opts.smokeTest = true;
        } else if (arg == "--dev-url" && i + 1 < argc) {
            opts.devUrl = wcc::WideToUtf8(argv[++i]);
        } else if (arg == "--test-video" && i + 1 < argc) {
            opts.testVideoPath = wcc::WideToUtf8(argv[++i]);
            opts.smokeTest = true;
        } else if (arg == "--test-image" && i + 1 < argc) {
            opts.testImagePath = wcc::WideToUtf8(argv[++i]);
            opts.smokeTest = true;
        } else if (arg == "--test-web" && i + 1 < argc) {
            opts.testWebDir = wcc::WideToUtf8(argv[++i]);
            opts.smokeTest = true;
        } else if (arg == "--test-download-store" && i + 1 < argc) {
            opts.testDownloadStoreUrl = wcc::WideToUtf8(argv[++i]);
            opts.smokeTest = true;
        } else if (arg == "--test-public-url" && i + 1 < argc) {
            opts.testPublicUrl = wcc::WideToUtf8(argv[++i]);
            opts.smokeTest = true;
        } else if (arg == "--hold-ms" && i + 1 < argc) {
            opts.holdMs = std::max(0, std::atoi(wcc::WideToUtf8(argv[++i]).c_str()));
        }
    }
    LocalFree(argv);
    return opts;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    // Enable Per-Monitor DPI Awareness V2 before creating any windows
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HRESULT coHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(coHr)) {
        MessageBoxW(nullptr, L"无法初始化 Windows 组件，请重新启动应用。", L"Rotating Black", MB_ICONERROR);
        return 1;
    }

    wcc::EngineOptions opts = ParseArgs();
    if (opts.smokeTest) {
        AttachConsoleIfNeeded();
        if (!wcc::UseIsolatedTestDirectory()) { CoUninitialize(); return 1; }
    }


    // Enforce single instance in normal interactive mode
    HANDLE singleInstanceMutex = nullptr;
    if (!opts.smokeTest) {
        singleInstanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\WallpaperCC_SingleInstance_Mutex");
        if (!singleInstanceMutex) { CoUninitialize(); return 1; }
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            // Wake existing instance window if running
            HWND existing = FindWindowW(L"WallpaperCC_EngineDispatcher", nullptr);
            for (int i = 0; !existing && i < 20; ++i) {
                Sleep(50);
                existing = FindWindowW(L"WallpaperCC_EngineDispatcher", nullptr);
            }
            if (existing && !opts.startMinimized) {
                PostMessageW(existing, WM_APP + 21, 0, 0);
            }
            CloseHandle(singleInstanceMutex);
            CoUninitialize();
            return 0;
        }
    }

    int exitCode = 0;
    try {
        wcc::Logger::Init(opts.smokeTest);
        wcc::WallpaperEngine engine;
        if (!engine.Initialize(opts)) {
            wcc::Logger::Error("WallpaperEngine initialization failed.");
            exitCode = 1;
        } else if (opts.smokeTest) {
            exitCode = engine.RunSmokeTest(opts);
        } else {
            exitCode = engine.RunMessageLoop();
        }
    } catch (const std::exception& ex) {
        wcc::Logger::Error(std::string("Engine error: ") + ex.what());
        if (!opts.smokeTest) MessageBoxW(nullptr, L"启动或运行失败，请检查数据目录权限与磁盘空间。", L"Rotating Black", MB_ICONERROR);
        exitCode = 1;
    }
    if (opts.smokeTest) {
        std::error_code ignored;
        std::filesystem::remove_all(wcc::GetAppDataDir(), ignored);
    }

    if (singleInstanceMutex) {
        ReleaseMutex(singleInstanceMutex);
        CloseHandle(singleInstanceMutex);
    }
    CoUninitialize();
    return exitCode;
}
