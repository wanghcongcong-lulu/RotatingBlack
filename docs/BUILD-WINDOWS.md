# Building Rotating Black for Windows

This source snapshot targets Windows 10 and 11 on x64. It is based on the 1.7.6 client. The build produces a desktop executable and its web UI. It does not launch the app or create an installer.

## Prerequisites

- Visual Studio 2022 or Build Tools 2022 with **Desktop development with C++**, MSVC v143 and the Windows SDK
- CMake 3.24 or newer, either on `PATH` or installed with Visual Studio 2022
- Node.js 22 or newer with npm, and Windows PowerShell
- Microsoft Edge WebView2 Runtime on the computer where the app will run

## Build

Open PowerShell in the repository root and run

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-windows.ps1
```

The script installs the packages pinned in `ui/package-lock.json`, generates the Studio page, runs TypeScript and Vite, and builds the `WallpaperCC` CMake target in Release mode. Keep `engine/build/Release/RotatingBlack.exe` and the adjacent `ui/` directory together. The internal target name is retained for compatibility.

On a fresh checkout, npm needs access to the npm registry. CMake calls [fetch_deps.ps1](../engine/scripts/fetch_deps.ps1) to download Microsoft.Web.WebView2 1.0.2903.40 from NuGet and nlohmann/json 3.11.3 from GitHub. For an offline build, populate the npm cache and provide these files before configuring CMake.

- `engine/third_party/webview2/include/` with the SDK's native headers
- `engine/third_party/webview2/lib/x64/WebView2LoaderStatic.lib`
- `engine/third_party/nlohmann/json.hpp`

## Working on the UI

After installing dependencies, run `npm.cmd --prefix ui run dev` to preview the panel with demo data. Use the full build script to refresh the UI in the native output directory. The generated file `ui/public/studio.html` comes from `ui/studio/`.

For desktop testing, use a separate Windows account or VM. A normal launch can interact with an installed copy and its settings. The public snapshot omits release signing tools, private services, sample wallpaper packs and bundled catalog previews. Studio uses the included onboarding artwork for its demo. Online catalog access depends on the public service.

## Windows 中文构建说明

在 Windows 10 或 11 x64 上安装 Visual Studio 2022 的「使用 C++ 的桌面开发」工作负载、MSVC v143、Windows SDK、CMake 3.24 及以上版本和带 npm 的 Node.js 22 及以上版本。运行程序的电脑还需要 WebView2 Runtime。

从仓库根目录执行上面的 PowerShell 命令。首次构建会从 npm、NuGet 和 GitHub 获取依赖。离线构建需先准备 npm 缓存和上方列出的 SDK 文件。编译完成后，请将 `engine/build/Release/RotatingBlack.exe` 与同目录下的 `ui/` 一起保留。

此脚本只构建客户端，不启动程序。正常启动可能使用已安装版本的设置，建议在独立 Windows 账户或虚拟机里试运行。公开源码基于 1.7.6，未附带安装包制作、签名工具、样例壁纸包和离线云库封面。创作中心使用内置引导图作为示例，在线目录取决于公共服务的可用性。
