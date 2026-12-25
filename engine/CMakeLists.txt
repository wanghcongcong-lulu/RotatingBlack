cmake_minimum_required(VERSION 3.24)
project(WallpaperCC VERSION 1.7.6 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Ensure dependencies exist
set(WEBVIEW2_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/include")
set(WEBVIEW2_LIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/lib/x64")
set(NLOHMANN_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party")

if(NOT EXISTS "${WEBVIEW2_INCLUDE_DIR}/WebView2.h" OR NOT EXISTS "${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib" OR NOT EXISTS "${NLOHMANN_INCLUDE_DIR}/nlohmann/json.hpp")
    message(STATUS "Fetching third_party dependencies...")
    execute_process(
        COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/fetch_deps.ps1" -EngineDir "${CMAKE_CURRENT_SOURCE_DIR}"
        RESULT_VARIABLE FETCH_RES
    )
    if(NOT FETCH_RES EQUAL 0)
        message(FATAL_ERROR "Failed to fetch third_party dependencies")
    endif()
endif()

set(ENGINE_SOURCES
    src/main.cpp
    src/utils/StringUtil.cpp
    src/utils/Logger.cpp
    src/core/DataLocation.cpp
    src/core/Storage.cpp
    src/core/WallpaperFiles.cpp
    src/core/WallpaperRemoval.cpp
    src/core/WallpaperEngine.cpp
    src/desktop/DesktopHost.cpp
    src/desktop/MonitorManager.cpp
    src/renderers/VideoRenderer.cpp
    src/renderers/WebRenderer.cpp
    src/renderers/ImageRenderer.cpp
    src/system/ActivityMonitor.cpp
    src/system/LoopbackAudio.cpp
    src/system/CacheManager.cpp
    src/system/DownloadManager.cpp
    src/system/AppUpdate.cpp
    src/system/PlaylistScheduler.cpp
    src/system/AutoStart.cpp
    src/system/FilePicker.cpp
    src/ui/TrayIcon.cpp
    src/ui/MainWindow.cpp
    resources/app.rc
)

add_executable(WallpaperCC WIN32 ${ENGINE_SOURCES})
set_target_properties(WallpaperCC PROPERTIES OUTPUT_NAME RotatingBlack)

# Use static MSVC runtime (/MT) to match WebView2LoaderStatic.lib cleanly and produce a standalone EXE
set_property(TARGET WallpaperCC PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
)

target_include_directories(WallpaperCC PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${WEBVIEW2_INCLUDE_DIR}"
    "${NLOHMANN_INCLUDE_DIR}"
)

target_compile_definitions(WallpaperCC PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
    WALLPAPERCC_VERSION="${PROJECT_VERSION}"
    WALLPAPERCC_FILE_VERSION=${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},0
)

if(MSVC)
    target_compile_options(WallpaperCC PRIVATE
        /W3
        /EHsc
        /utf-8
        /permissive-
    )
    # Prevent manifest duplication since app.rc embeds app.manifest
    target_link_options(WallpaperCC PRIVATE /MANIFEST:NO)
endif()

target_link_libraries(WallpaperCC PRIVATE
    "${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib"
    d3d11.lib
    dxgi.lib
    dcomp.lib
    d2d1.lib
    windowscodecs.lib
    mfplat.lib
    mfuuid.lib
    mf.lib
    dwmapi.lib
    winhttp.lib
    shlwapi.lib
    shell32.lib
    ole32.lib
    oleaut32.lib
    comctl32.lib
    advapi32.lib
    user32.lib
    gdi32.lib
    uxtheme.lib
    shcore.lib
    version.lib
    bcrypt.lib
    winmm.lib
    wtsapi32.lib
    uuid.lib
)

# Sync built frontend (ui/dist) next to WallpaperCC.exe (Release/ui) if present
set(UI_DIST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../ui/dist")
if(EXISTS "${UI_DIST_DIR}/index.html")
    # A UI-only rebuild must also refresh the package when the EXE is up to date.
    add_custom_target(SyncWallpaperUi
        COMMAND "${CMAKE_COMMAND}" "-DUI_SOURCE=${UI_DIST_DIR}"
            "-DUI_OUTPUT=$<TARGET_FILE_DIR:WallpaperCC>/ui"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/SyncUi.cmake"
        VERBATIM
    )
    add_dependencies(WallpaperCC SyncWallpaperUi)
endif()
