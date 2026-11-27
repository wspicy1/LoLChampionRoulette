// ImageCache.h - serves champion/item artwork to the page from a disk cache, downloading
// missing files from Data Dragon on background threads. Makes the app work offline once
// artwork has been seen, and lets WebView2 show a placeholder when an image is unavailable.
#pragma once

#include "../Core/DataDragon.h"
#include "Com.h"

#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace lol::win {

constexpr const wchar_t* kImageHostPrefix = L"https://img.lolroulette/";

class ImageCache {
public:
    // Results are delivered by posting `message` to `notifyWindow`; forward it to OnMessage().
    ImageCache(std::filesystem::path cacheDir, std::shared_ptr<IHttpClient> http, HWND notifyWindow, UINT message);
    ~ImageCache();
    ImageCache(const ImageCache&) = delete;
    ImageCache& operator=(const ImageCache&) = delete;

    // UI thread. Called from the WebResourceRequested event.
    void HandleRequest(ICoreWebView2Environment* env, ICoreWebView2WebResourceRequestedEventArgs* args);
    // UI thread. `lParam` of the posted message.
    void OnMessage(ICoreWebView2Environment* env, LPARAM lParam);

    struct Shared; // worker state (defined in .cpp)

private:
    struct Waiter {
        ComPtr<ICoreWebView2WebResourceRequestedEventArgs> args;
        ComPtr<ICoreWebView2Deferral> deferral;
    };
    void Respond(ICoreWebView2Environment* env, ICoreWebView2WebResourceRequestedEventArgs* args, int status,
                 const std::string& contentType, const std::string& bytes);

    std::shared_ptr<Shared> shared_;
    std::map<std::string, std::vector<Waiter>> waiting_; // asset path -> requests waiting for it
};

} // namespace lol::win
