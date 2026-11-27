// WinHttpClient.h - HTTPS GET via WinHTTP (system proxy aware, thread-safe).
#pragma once

#include "../Core/DataDragon.h"

#include <string>

namespace lol::win {

class WinHttpClient final : public IHttpClient {
public:
    WinHttpClient();
    ~WinHttpClient() override;
    WinHttpClient(const WinHttpClient&) = delete;
    WinHttpClient& operator=(const WinHttpClient&) = delete;

    bool Get(const std::string& url, std::string& body, std::string& error) override;

private:
    void* session_ = nullptr; // HINTERNET
};

} // namespace lol::win
