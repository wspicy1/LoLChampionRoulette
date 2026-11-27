// AppWindow.h - the native Win32 window that hosts the WebView2 UI and owns the C++ core.
#pragma once

#include "../Core/CommandRouter.h"
#include "../Core/DataDragon.h"
#include "../Core/GameEngine.h"
#include "../Core/SaveStore.h"
#include "Com.h"
#include "ImageCache.h"
#include "LiveService.h"

#include <filesystem>
#include <memory>
#include <string>

namespace lol::win {

constexpr const wchar_t* kWindowClass = L"LoLChampionRoulette.MainWindow";
constexpr const wchar_t* kAppHost = L"app.lolroulette";
constexpr const wchar_t* kAppOrigin = L"https://app.lolroulette/";
constexpr const char* kAppVersion = "1.0.0";

class AppWindow {
public:
    AppWindow();
    ~AppWindow();
    bool Create(HINSTANCE instance, int showCommand);
    HWND Handle() const { return hwnd_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);

    void InitCore();
    void RegisterHostCommands();
    void InitWebView();
    HRESULT OnEnvironmentCreated(HRESULT result, ICoreWebView2Environment* env);
    HRESULT OnControllerCreated(HRESULT result, ICoreWebView2Controller* controller);
    void ConfigureWebView();
    void OnWebMessage(ICoreWebView2WebMessageReceivedEventArgs* args);

    void StartDataLoad();
    void ApplyData(GameDataBundle* bundle);

    void PostToPage(const Json& message);
    void PushEvent(const std::string& name, const Json& data);
    void ResizeWebView();
    void SetFullscreen(bool on);
    void SavePlacement();
    void RestorePlacement(int showCommand);
    void ApplyDarkTitleBar();
    bool Persist(std::string& error);

    HWND hwnd_ = nullptr;
    HINSTANCE instance_ = nullptr;

    // paths
    std::filesystem::path appDir_, dataDir_, ddragonCacheDir_, imageCacheDir_, webViewDataDir_, webDir_;

    // core
    std::unique_ptr<SaveStore> store_;
    AppState state_;
    std::unique_ptr<GameEngine> engine_;
    std::unique_ptr<CommandRouter> router_;
    std::shared_ptr<IHttpClient> http_;
    bool dataLoading_ = false;
    bool reloadAfterLoad_ = false; // language changed while a download was running

    // WebView2
    ComPtr<ICoreWebView2Environment> env_;
    ComPtr<ICoreWebView2Controller> controller_;
    ComPtr<ICoreWebView2> webview_;
    std::unique_ptr<ImageCache> images_;
    std::unique_ptr<LiveService> live_;
    bool pageReady_ = false;

    // fullscreen
    bool fullscreen_ = false;
    WINDOWPLACEMENT savedPlacement_{};
    LONG_PTR savedStyle_ = 0;
};

} // namespace lol::win
