#include "AppWindow.h"

#include "../Resources/resource.h"
#include "WinHttpClient.h"
#include "WinUtil.h"

#include <dwmapi.h>

#include <algorithm>

#include <thread>

namespace fs = std::filesystem;

namespace lol::win {

namespace {
constexpr UINT WM_APP_DATA_LOADED = WM_APP + 1;
constexpr UINT WM_APP_IMAGE_DONE = WM_APP + 2;
constexpr UINT WM_APP_LIVE = WM_APP + 3;
constexpr COLORREF kBackground = RGB(9, 10, 13);
constexpr int kDefaultWidth = 1440, kDefaultHeight = 900, kMinWidth = 1024, kMinHeight = 680;

std::wstring TakeString(LPWSTR s) {
    std::wstring out = s ? s : L"";
    if (s) CoTaskMemFree(s);
    return out;
}

bool StartsWith(const std::wstring& s, const wchar_t* prefix) {
    const size_t n = wcslen(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

UINT DpiFor(HWND hwnd) {
    using Fn = UINT(WINAPI*)(HWND);
    static Fn fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")));
    return (fn && hwnd) ? fn(hwnd) : 96;
}

bool DevToolsAllowed() {
#ifdef _DEBUG
    return true;
#else
    wchar_t v[8] = {};
    return GetEnvironmentVariableW(L"LOLROULETTE_DEVTOOLS", v, 8) > 0 && v[0] == L'1';
#endif
}
} // namespace

AppWindow::AppWindow() = default;
AppWindow::~AppWindow() = default;

// ------------------------------------------------------------------ setup

bool AppWindow::Create(HINSTANCE instance, int showCommand) {
    instance_ = instance;
    InitCore();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &AppWindow::WndProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                               GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(kBackground);
    wc.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&wc)) return false;

    // size the window for the primary monitor's DPI and work area
    HDC screen = GetDC(nullptr);
    const int dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int workW = work.right - work.left, workH = work.bottom - work.top;
    const int w = std::min(MulDiv(kDefaultWidth, dpi, 96), workW * 92 / 100);
    const int h = std::min(MulDiv(kDefaultHeight, dpi, 96), workH * 92 / 100);

    hwnd_ = CreateWindowExW(0, kWindowClass, L"LoL Champion Roulette", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            work.left + (workW - w) / 2, work.top + (workH - h) / 2, w, h, nullptr, nullptr, instance, this);
    if (!hwnd_) return false;

    ApplyDarkTitleBar();
    RestorePlacement(showCommand);
    UpdateWindow(hwnd_);

    images_ = std::make_unique<ImageCache>(imageCacheDir_, http_, hwnd_, WM_APP_IMAGE_DONE);
    live_ = std::make_unique<LiveService>(hwnd_, WM_APP_LIVE);
    live_->SetEnabled(state_.settings.liveTracking || state_.settings.liveRankSync);
    StartDataLoad();
    InitWebView();
    return true;
}

void AppWindow::InitCore() {
    appDir_ = AppDataDirectory();
    dataDir_ = appDir_ / L"data";
    ddragonCacheDir_ = appDir_ / L"cache" / L"ddragon";
    imageCacheDir_ = appDir_ / L"cache" / L"img";
    webViewDataDir_ = appDir_ / L"WebView2";
    webDir_ = FindWebDirectory();
    InitLog(appDir_ / L"app.log");
    Log(std::string("starting LoL Champion Roulette ") + kAppVersion + ", web folder: " + WideToUtf8(webDir_.wstring()));

    store_ = std::make_unique<SaveStore>(dataDir_);
    LoadReport report;
    state_ = store_->Load(report);
    for (const auto& w : report.warnings) Log("save: " + w);

    engine_ = std::make_unique<GameEngine>(state_);
    router_ = std::make_unique<CommandRouter>(*engine_, [this](std::string& err) { return Persist(err); });
    std::vector<std::string> notices;
    // notice codes are translated by the UI
    if (report.recoveredFromBackup) notices.push_back("SAVE_RESTORED");
    else if (!report.quarantinedFile.empty()) notices.push_back("SAVE_QUARANTINED:" + report.quarantinedFile);
    router_->SetStartupNotices(notices);
    router_->SetSettingsHook([this](const Settings& before, const Settings& after) {
        if (before.language != after.language) StartDataLoad(); // champion & item names in the new language
        if (live_) live_->SetEnabled(after.liveTracking || after.liveRankSync);
    });
    http_ = std::make_shared<WinHttpClient>();
    RegisterHostCommands();
}

bool AppWindow::Persist(std::string& error) {
    const bool ok = store_->Save(state_, &error);
    if (!ok) Log("save failed: " + error);
    return ok;
}

void AppWindow::RegisterHostCommands() {
    router_->RegisterHostCommand("retryData", [this](const Json&) {
        StartDataLoad();
        return Json{{"state", router_->StatePayload()}};
    });
    router_->RegisterHostCommand("setFullscreen", [this](const Json& args) {
        const bool on = args.contains("fullscreen") && args["fullscreen"].is_boolean() ? args["fullscreen"].get<bool>() : !fullscreen_;
        SetFullscreen(on);
        return Json{{"fullscreen", fullscreen_}};
    });
    router_->RegisterHostCommand("openDataFolder", [this](const Json&) {
        OpenInShell(appDir_.wstring());
        return Json::object();
    });
    router_->RegisterHostCommand("openExternal", [](const Json& args) {
        // only a fixed set of informational links may leave the app
        const std::string url = JStr(args, "url");
        static const char* allowed[] = {"https://developer.riotgames.com/docs/lol", "https://www.leagueoflegends.com/",
                                        "https://go.microsoft.com/fwlink/p/?LinkId=2124703"};
        for (const char* a : allowed)
            if (url == a) { OpenInShell(Utf8ToWide(url)); return Json{{"opened", true}}; }
        throw GameError("INVALID_ARGUMENT", "That link is not allowed.");
    });
    router_->RegisterHostCommand("getAppInfo", [this](const Json&) {
        return Json{{"appVersion", kAppVersion}, {"dataFolder", WideToUtf8(appDir_.wstring())}, {"fullscreen", fullscreen_}};
    });
}

// ------------------------------------------------------------------ data

void AppWindow::StartDataLoad() {
    if (dataLoading_) { reloadAfterLoad_ = true; return; }
    dataLoading_ = true;
    DataStatus& st = router_->Status();
    st.phase = engine_->DataReady() ? "ready" : "loading"; // keep using current data while refreshing
    st.error.clear();
    HWND hwnd = hwnd_;
    const std::string locale = DataDragonLocale(state_.settings.language);
    fs::path cache = ddragonCacheDir_ / Utf8ToWide(locale); // one cache per language
    std::shared_ptr<IHttpClient> http = http_;
    std::thread([hwnd, cache, http, locale] {
        DataDragonService service(cache, http.get(), locale);
        auto* bundle = new GameDataBundle(service.Load());
        if (!PostMessageW(hwnd, WM_APP_DATA_LOADED, 0, reinterpret_cast<LPARAM>(bundle))) delete bundle;
    }).detach();
}

void AppWindow::ApplyData(GameDataBundle* raw) {
    std::unique_ptr<GameDataBundle> bundle(raw);
    dataLoading_ = false;
    if (reloadAfterLoad_ || bundle->locale != DataDragonLocale(state_.settings.language)) {
        reloadAfterLoad_ = false;
        if (bundle->locale != DataDragonLocale(state_.settings.language)) { StartDataLoad(); return; }
    }
    DataStatus& st = router_->Status();
    st.warnings = bundle->warnings;
    for (const auto& w : bundle->warnings) Log("data: " + w);
    if (bundle->ok) {
        // optional user-editable lane pools: %LOCALAPPDATA%\LoLChampionRoulette\data\lane-overrides.json
        std::string text;
        if (ReadTextFile(dataDir_ / L"lane-overrides.json", text)) {
            Json overrides = Json::parse(text, nullptr, false);
            if (!overrides.is_discarded()) bundle->champions->ApplyLaneOverrides(overrides);
            else Log("lane-overrides.json is not valid JSON; ignored");
        }
        router_->SetData(bundle->champions, bundle->items);
        st.phase = "ready";
        st.version = bundle->version;
        st.source = bundle->source;
        st.locale = bundle->locale;
        st.offline = bundle->offline;
        st.error.clear();
        Log("data ready: patch " + bundle->version + " (" + bundle->source + "), " + std::to_string(bundle->champions->Size()) + " champions");
    } else if (!engine_->DataReady()) {
        st.phase = "error";
        st.error = bundle->error;
        st.offline = bundle->offline;
        Log("data error: " + bundle->error);
    }
    PushEvent("state", Json{{"state", router_->StatePayload()}});
}

// ------------------------------------------------------------------ WebView2

void AppWindow::InitWebView() {
    std::error_code ec;
    fs::create_directories(webViewDataDir_, ec);
    const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, webViewDataDir_.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this](HRESULT result, ICoreWebView2Environment* env) { return OnEnvironmentCreated(result, env); })
            .Get());
    if (FAILED(hr)) OnEnvironmentCreated(hr, nullptr);
}

HRESULT AppWindow::OnEnvironmentCreated(HRESULT result, ICoreWebView2Environment* env) {
    if (FAILED(result) || !env) {
        Log("WebView2 environment failed: 0x" + std::to_string(static_cast<unsigned long>(result)));
        const int choice = MessageBoxW(hwnd_,
            L"LoL Champion Roulette needs the Microsoft Edge WebView2 Runtime, which is not installed or could not start.\n\n"
            L"It is built into Windows 11 and most Windows 10 PCs. Open the download page now?",
            L"WebView2 Runtime required", MB_ICONWARNING | MB_YESNO);
        if (choice == IDYES) OpenInShell(L"https://go.microsoft.com/fwlink/p/?LinkId=2124703");
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        return S_OK;
    }
    env_ = env;
    return env_->CreateCoreWebView2Controller(
        hwnd_, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                   [this](HRESULT r, ICoreWebView2Controller* c) { return OnControllerCreated(r, c); })
                   .Get());
}

HRESULT AppWindow::OnControllerCreated(HRESULT result, ICoreWebView2Controller* controller) {
    if (FAILED(result) || !controller) {
        Log("WebView2 controller failed: " + std::to_string(static_cast<unsigned long>(result)));
        MessageBoxW(hwnd_, L"The WebView2 control could not be created. Please restart the application.", L"LoL Champion Roulette",
                    MB_ICONERROR);
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        return S_OK;
    }
    controller_ = controller;
    controller_->get_CoreWebView2(webview_.Put());
    if (auto c2 = controller_.As<ICoreWebView2Controller2>()) {
        COREWEBVIEW2_COLOR bg{255, GetRValue(kBackground), GetGValue(kBackground), GetBValue(kBackground)};
        c2->put_DefaultBackgroundColor(bg);
    }
    ConfigureWebView();
    ResizeWebView();
    controller_->put_IsVisible(TRUE);
    webview_->Navigate((std::wstring(kAppOrigin) + L"index.html").c_str());
    return S_OK;
}

void AppWindow::ConfigureWebView() {
    ComPtr<ICoreWebView2Settings> settings;
    webview_->get_Settings(settings.Put());
    if (settings) {
        const bool dev = DevToolsAllowed();
        settings->put_IsScriptEnabled(TRUE);
        settings->put_IsWebMessageEnabled(TRUE);
        settings->put_AreHostObjectsAllowed(FALSE); // the only bridge is the JSON message channel
        settings->put_AreDefaultScriptDialogsEnabled(FALSE);
        settings->put_AreDevToolsEnabled(dev ? TRUE : FALSE);
        settings->put_AreDefaultContextMenusEnabled(dev ? TRUE : FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_IsZoomControlEnabled(FALSE);
        if (auto s3 = settings.As<ICoreWebView2Settings3>()) s3->put_AreBrowserAcceleratorKeysEnabled(dev ? TRUE : FALSE);
    }

    // serve the UI from disk under a private https origin
    if (auto wv3 = webview_.As<ICoreWebView2_3>())
        wv3->SetVirtualHostNameToFolderMapping(kAppHost, webDir_.c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
    else
        Log("WebView2 runtime is too old for virtual host mapping");

    // artwork goes through the C++ image cache
    webview_->AddWebResourceRequestedFilter((std::wstring(kImageHostPrefix) + L"*").c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    EventRegistrationToken token{};
    webview_->add_WebResourceRequested(
        Callback<ICoreWebView2WebResourceRequestedEventHandler>([this](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) {
            if (images_ && env_) images_->HandleRequest(env_.Get(), args);
            return S_OK;
        }).Get(),
        &token);

    webview_->add_WebMessageReceived(
        Callback<ICoreWebView2WebMessageReceivedEventHandler>([this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
            OnWebMessage(args);
            return S_OK;
        }).Get(),
        &token);

    // the window may only ever show the bundled UI
    webview_->add_NavigationStarting(
        Callback<ICoreWebView2NavigationStartingEventHandler>([](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) {
            LPWSTR raw = nullptr;
            args->get_Uri(&raw);
            const std::wstring uri = TakeString(raw);
            if (!StartsWith(uri, kAppOrigin)) {
                args->put_Cancel(TRUE);
                Log("blocked navigation to " + WideToUtf8(uri));
            }
            return S_OK;
        }).Get(),
        &token);
    webview_->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) {
            args->put_Handled(TRUE); // no popups
            return S_OK;
        }).Get(),
        &token);
    webview_->add_NavigationCompleted(
        Callback<ICoreWebView2NavigationCompletedEventHandler>([this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) {
            BOOL ok = FALSE;
            args->get_IsSuccess(&ok);
            pageReady_ = ok == TRUE;
            if (!ok) {
                Log("UI failed to load from " + WideToUtf8(webDir_.wstring()));
                MessageBoxW(hwnd_, (L"The user interface could not be loaded from:\n" + webDir_.wstring() +
                                    L"\n\nMake sure the 'web' folder is next to LoLChampionRoulette.exe.").c_str(),
                            L"LoL Champion Roulette", MB_ICONERROR);
            }
            return S_OK;
        }).Get(),
        &token);
    webview_->add_ProcessFailed(
        Callback<ICoreWebView2ProcessFailedEventHandler>([this](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) {
            COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
            args->get_ProcessFailedKind(&kind);
            Log("WebView2 process failed, kind " + std::to_string(static_cast<int>(kind)));
            if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) {
                // the whole browser went away: rebuild the control
                if (controller_) controller_->Close();
                controller_.Reset();
                webview_.Reset();
                env_.Reset();
                InitWebView();
            } else if (webview_) {
                webview_->Reload();
            }
            return S_OK;
        }).Get(),
        &token);
}

void AppWindow::OnWebMessage(ICoreWebView2WebMessageReceivedEventArgs* args) {
    LPWSTR raw = nullptr;
    args->get_Source(&raw);
    if (!StartsWith(TakeString(raw), kAppOrigin)) return; // only our own page may talk to the core
    raw = nullptr;
    if (FAILED(args->TryGetWebMessageAsString(&raw)) || !raw) return;
    const std::string message = WideToUtf8(TakeString(raw));
    PostToPage(router_->HandleRaw(message));
}

void AppWindow::PostToPage(const Json& message) {
    if (!webview_) return;
    const std::string text = message.dump(-1, ' ', false, Json::error_handler_t::replace);
    webview_->PostWebMessageAsJson(Utf8ToWide(text).c_str());
}

void AppWindow::PushEvent(const std::string& name, const Json& data) {
    PostToPage(Json{{"type", "event"}, {"name", name}, {"data", data}});
}

void AppWindow::ResizeWebView() {
    if (!controller_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    controller_->put_Bounds(rc);
}

// ------------------------------------------------------------------ window state

void AppWindow::ApplyDarkTitleBar() {
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    COLORREF caption = kBackground;
    DwmSetWindowAttribute(hwnd_, 35 /* DWMWA_CAPTION_COLOR (Windows 11) */, &caption, sizeof(caption));
}

void AppWindow::SetFullscreen(bool on) {
    if (on == fullscreen_) return;
    if (on) {
        savedPlacement_.length = sizeof(savedPlacement_);
        GetWindowPlacement(hwnd_, &savedPlacement_);
        savedStyle_ = GetWindowLongPtrW(hwnd_, GWL_STYLE);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongPtrW(hwnd_, GWL_STYLE, (savedStyle_ & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        SetWindowPos(hwnd_, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrW(hwnd_, GWL_STYLE, savedStyle_);
        SetWindowPlacement(hwnd_, &savedPlacement_);
        SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    fullscreen_ = on;
    PushEvent("fullscreen", Json{{"fullscreen", on}});
}

void AppWindow::SavePlacement() {
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    if (fullscreen_) wp = savedPlacement_;
    else if (!GetWindowPlacement(hwnd_, &wp)) return;
    const RECT& r = wp.rcNormalPosition;
    state_.window = {{"x", r.left}, {"y", r.top}, {"w", r.right - r.left}, {"h", r.bottom - r.top},
                     {"maximized", wp.showCmd == SW_SHOWMAXIMIZED || (fullscreen_ && (wp.flags & WPF_RESTORETOMAXIMIZED))}};
    std::string err;
    Persist(err);
}

void AppWindow::RestorePlacement(int showCommand) {
    const Json& w = state_.window;
    if (w.is_object() && w.contains("w") && w.contains("h")) {
        RECT r{static_cast<LONG>(JInt(w, "x")), static_cast<LONG>(JInt(w, "y")), 0, 0};
        r.right = r.left + static_cast<LONG>(std::max<long long>(kMinWidth / 2, JInt(w, "w")));
        r.bottom = r.top + static_cast<LONG>(std::max<long long>(kMinHeight / 2, JInt(w, "h")));
        // only restore if the saved rectangle is still on a connected monitor
        if (MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) {
            WINDOWPLACEMENT wp{};
            wp.length = sizeof(wp);
            wp.rcNormalPosition = r;
            wp.showCmd = JBool(w, "maximized") ? SW_SHOWMAXIMIZED : (showCommand == SW_SHOWMINIMIZED ? SW_SHOWMINIMIZED : SW_SHOWNORMAL);
            SetWindowPlacement(hwnd_, &wp);
            return;
        }
    }
    ShowWindow(hwnd_, showCommand);
}

// ------------------------------------------------------------------ message loop

LRESULT CALLBACK AppWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    AppWindow* self = reinterpret_cast<AppWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<AppWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    }
    return self ? self->HandleMessage(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT AppWindow::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        ResizeWebView();
        return 0;
    case WM_MOVE:
    case WM_MOVING:
        if (controller_) controller_->NotifyParentWindowPositionChanged();
        break;
    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        const UINT dpi = DpiFor(hwnd_);
        mmi->ptMinTrackSize.x = MulDiv(kMinWidth, static_cast<int>(dpi), 96);
        mmi->ptMinTrackSize.y = MulDiv(kMinHeight, static_cast<int>(dpi), 96);
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_APP_DATA_LOADED:
        ApplyData(reinterpret_cast<GameDataBundle*>(lp));
        return 0;
    case WM_APP_LIVE: {
        std::unique_ptr<LiveService::Message> m(reinterpret_cast<LiveService::Message*>(lp));
        Json payload = Json::parse(m->body, nullptr, false);
        if (!payload.is_discarded()) {
            const Json events = router_->HandleLiveEvent(m->kind, payload);
            for (const auto& e : events) PushEvent(e["name"].get<std::string>(), e["data"]);
            if (m->kind == "eog" && !events.empty()) Log("live: processed end-of-game result");
        }
        return 0;
    }
    case WM_APP_IMAGE_DONE:
        if (images_) images_->OnMessage(env_.Get(), lp);
        return 0;
    case WM_CLOSE:
        SavePlacement();
        DestroyWindow(hwnd_);
        return 0;
    case WM_DESTROY:
        live_.reset();
        images_.reset();
        if (controller_) controller_->Close();
        controller_.Reset();
        webview_.Reset();
        env_.Reset();
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace lol::win
