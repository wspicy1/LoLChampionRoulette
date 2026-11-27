#include "ImageCache.h"

#include "../Core/AssetPath.h"
#include "../Core/SaveStore.h"
#include "WinUtil.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace fs = std::filesystem;

namespace lol::win {

namespace {
constexpr int kWorkers = 4;
constexpr auto kRetryAfter = std::chrono::seconds(45); // don't hammer the network while offline

struct Result {
    std::string path;
    bool ok = false;
    std::string bytes;
};

fs::path LocalFile(const fs::path& root, const std::string& assetPath) {
    fs::path p = root;
    std::string part;
    for (char c : assetPath) {
        if (c == '/') { p /= part; part.clear(); }
        else part += c;
    }
    return p / part;
}

// Offline fallback for versioned artwork: any cached patch's copy of the same file.
bool FindOtherVersion(const fs::path& root, const std::string& assetPath, std::string& bytes) {
    const std::string tail = VersionlessTail(assetPath);
    if (tail.empty()) return false;
    std::error_code ec;
    const fs::path cdn = root / "cdn";
    if (!fs::is_directory(cdn, ec)) return false;
    for (const auto& entry : fs::directory_iterator(cdn, ec)) {
        if (!entry.is_directory(ec) || entry.path().filename() == "img") continue;
        const fs::path candidate = LocalFile(entry.path(), tail);
        if (fs::exists(candidate, ec) && ReadTextFile(candidate, bytes) && !bytes.empty()) return true;
    }
    return false;
}
} // namespace

struct ImageCache::Shared {
    fs::path root;
    std::shared_ptr<IHttpClient> http;
    HWND hwnd = nullptr;
    UINT message = 0;

    std::mutex mutex;
    std::condition_variable cv;
    std::deque<std::string> queue;
    std::map<std::string, std::chrono::steady_clock::time_point> failedAt;
    bool stop = false;

    void Run() {
        for (;;) {
            std::string path;
            {
                std::unique_lock<std::mutex> lock(mutex);
                cv.wait(lock, [&] { return stop || !queue.empty(); });
                if (stop) return;
                path = std::move(queue.front());
                queue.pop_front();
            }
            auto* r = new Result{path, false, {}};
            std::string err;
            if (http->Get(std::string(kDataDragonBase) + "/" + path, r->bytes, err) && !r->bytes.empty()) {
                r->ok = true;
                WriteFileAtomic(LocalFile(root, path), r->bytes);
            } else {
                r->ok = FindOtherVersion(root, path, r->bytes);
                std::lock_guard<std::mutex> lock(mutex);
                failedAt[path] = std::chrono::steady_clock::now();
            }
            bool posted = false;
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (!stop) posted = PostMessageW(hwnd, message, 0, reinterpret_cast<LPARAM>(r)) != FALSE;
            }
            if (!posted) delete r;
        }
    }
};

ImageCache::ImageCache(fs::path cacheDir, std::shared_ptr<IHttpClient> http, HWND notifyWindow, UINT message)
    : shared_(std::make_shared<Shared>()) {
    shared_->root = std::move(cacheDir);
    shared_->http = std::move(http);
    shared_->hwnd = notifyWindow;
    shared_->message = message;
    for (int i = 0; i < kWorkers; ++i) {
        std::shared_ptr<Shared> s = shared_;
        std::thread([s] { s->Run(); }).detach(); // a hung download must never block app exit
    }
}

ImageCache::~ImageCache() {
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        shared_->stop = true;
        shared_->queue.clear();
    }
    shared_->cv.notify_all();
    for (auto& [path, list] : waiting_)
        for (auto& w : list) w.deferral->Complete();
}

void ImageCache::Respond(ICoreWebView2Environment* env, ICoreWebView2WebResourceRequestedEventArgs* args, int status,
                         const std::string& contentType, const std::string& bytes) {
    ComPtr<IStream> stream;
    if (status == 200)
        stream = ComPtr<IStream>::Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), static_cast<UINT>(bytes.size())));
    const std::wstring headers = status == 200
        ? L"Content-Type: " + Utf8ToWide(contentType) + L"\r\nCache-Control: max-age=604800\r\nAccess-Control-Allow-Origin: https://app.lolroulette"
        : L"Content-Type: text/plain\r\nCache-Control: no-store";
    ComPtr<ICoreWebView2WebResourceResponse> response;
    if (SUCCEEDED(env->CreateWebResourceResponse(stream.Get(), status, status == 200 ? L"OK" : L"Not Found", headers.c_str(),
                                                 response.Put())))
        args->put_Response(response.Get());
}

void ImageCache::HandleRequest(ICoreWebView2Environment* env, ICoreWebView2WebResourceRequestedEventArgs* args) {
    ComPtr<ICoreWebView2WebResourceRequest> request;
    if (FAILED(args->get_Request(request.Put())) || !request) return;
    LPWSTR rawUri = nullptr;
    if (FAILED(request->get_Uri(&rawUri)) || !rawUri) return;
    std::wstring uri(rawUri);
    CoTaskMemFree(rawUri);

    const std::wstring prefix = kImageHostPrefix;
    if (uri.compare(0, prefix.size(), prefix) != 0) return;
    std::string path = WideToUtf8(uri.substr(prefix.size()));
    if (auto q = path.find_first_of("?#"); q != std::string::npos) path.resize(q);
    if (!IsValidAssetPath(path)) { Respond(env, args, 404, "", ""); return; }

    // 1) disk cache
    std::string bytes;
    std::error_code ec;
    const fs::path file = LocalFile(shared_->root, path);
    if (fs::exists(file, ec) && ReadTextFile(file, bytes) && !bytes.empty()) {
        Respond(env, args, 200, AssetContentType(path), bytes);
        return;
    }

    // 2) recently failed (offline): answer immediately, possibly from another patch's copy
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        auto it = shared_->failedAt.find(path);
        if (it != shared_->failedAt.end() && std::chrono::steady_clock::now() - it->second < kRetryAfter) {
            if (FindOtherVersion(shared_->root, path, bytes)) Respond(env, args, 200, AssetContentType(path), bytes);
            else Respond(env, args, 404, "", "");
            return;
        }
    }

    // 3) download in the background; the request waits on a deferral
    Waiter w;
    w.args = args;
    if (FAILED(args->GetDeferral(w.deferral.Put())) || !w.deferral) { Respond(env, args, 404, "", ""); return; }
    auto& list = waiting_[path];
    const bool first = list.empty();
    list.push_back(std::move(w));
    if (first) {
        {
            std::lock_guard<std::mutex> lock(shared_->mutex);
            shared_->queue.push_back(path);
        }
        shared_->cv.notify_one();
    }
}

void ImageCache::OnMessage(ICoreWebView2Environment* env, LPARAM lParam) {
    std::unique_ptr<Result> r(reinterpret_cast<Result*>(lParam));
    if (!r) return;
    auto it = waiting_.find(r->path);
    if (it == waiting_.end()) return;
    for (auto& w : it->second) {
        if (env) Respond(env, w.args.Get(), r->ok ? 200 : 404, AssetContentType(r->path), r->bytes);
        w.deferral->Complete();
    }
    waiting_.erase(it);
}

} // namespace lol::win
