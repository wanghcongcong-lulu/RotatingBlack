#pragma once

#include <windows.h>
#include <objbase.h>
#include <WebView2.h>
#include <wrl/client.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace wcc {

class MainWindow {
public:
    using MessageHandler = std::function<void(const std::string& jsonMessage)>;
    using CloseHandler = std::function<void()>;

    MainWindow();
    ~MainWindow();

    bool Create(const std::string& devUrl, MessageHandler onMessage, CloseHandler onCloseRequested);
    void Destroy();

    // Shows the window and creates WebView2 if it was previously reclaimed
    void ShowAndRestore();

    // Hides window AND destroys WebView2 controller to reclaim UI memory in background
    void HideAndReclaimMemory();

    // Posts a UTF-8 JSON message string to the UI WebView2 (if currently open)
    void PostJsonMessage(const std::string& jsonStr);

    // Executes frameless window actions: minimize, maximize, restore, close, drag
    void HandleWindowAction(const std::string& action);

    // Dynamically switches Windows 11 DWM Acrylic light/dark backdrop and removes outer grey border
    void ApplyThemeBackdrop(const std::string& theme);

    bool IsVisible() const;
    HWND GetHwnd() const { return hwnd_; }

private:
    struct SharedState {
        std::atomic<bool> alive{true};
    };

    static void EnsureClassRegistered();
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleWndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    void InitWebView();
    void NotifyUiFailure();
    void DestroyWebView();
    void OnEnvironmentReady(ICoreWebView2Environment* env);
    void OnControllerCreated(ICoreWebView2Controller* controller);
    void ResizeWebView();
    std::filesystem::path LocateUiDistDir() const;

    HWND hwnd_ = nullptr;
    std::string devUrl_;
    MessageHandler onMessage_;
    CloseHandler onCloseRequested_;

    std::shared_ptr<SharedState> webviewLife_;
    Microsoft::WRL::ComPtr<ICoreWebView2Environment> env_;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller_;
    Microsoft::WRL::ComPtr<ICoreWebView2> webview_;
    bool webviewInitializing_ = false;
    bool isLightTheme_ = false;
};

} // namespace wcc
