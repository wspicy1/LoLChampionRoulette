// LiveService.h - background thread that watches the running League of Legends client (LCU API).
//
// It finds the client through its lockfile (port + password), polls a few read-only endpoints over
// https://127.0.0.1 and posts what it reads to the UI thread, where CommandRouter::HandleLiveEvent decides
// what to do. It never sends anything to Riot servers and never changes anything in the client.
#pragma once

#include "WebView2Include.h"

#include <atomic>
#include <memory>
#include <string>

namespace lol::win {

class LiveService {
public:
    struct Message {
        std::string kind; // status | eog | history | ranked
        std::string body; // JSON text
    };

    // Messages are posted as `message` to `window` with a heap-allocated Message* in lParam (receiver deletes it).
    LiveService(HWND window, UINT message);
    ~LiveService();
    LiveService(const LiveService&) = delete;
    LiveService& operator=(const LiveService&) = delete;

    void SetEnabled(bool enabled);

    struct Shared; // worker state (defined in .cpp)

private:
    std::shared_ptr<Shared> shared_;
};

} // namespace lol::win
