#include "WinHttpClient.h"

#include "WebView2Include.h"
#include "WinUtil.h"

#include <winhttp.h>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

namespace lol::win {

namespace {
constexpr size_t kMaxBody = 32 * 1024 * 1024;

struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET v) : h(v) {}
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

std::string LastError(const char* what) {
    const DWORD e = GetLastError();
    switch (e) {
    case ERROR_WINHTTP_TIMEOUT: return std::string(what) + ": connection timed out";
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: return std::string(what) + ": no internet connection (host not found)";
    case ERROR_WINHTTP_CANNOT_CONNECT: return std::string(what) + ": cannot connect to server";
    case ERROR_WINHTTP_CONNECTION_ERROR: return std::string(what) + ": connection was reset";
    default: return std::string(what) + " failed (WinHTTP error " + std::to_string(e) + ")";
    }
}
} // namespace

WinHttpClient::WinHttpClient() {
    HINTERNET s = WinHttpOpen(L"LoLChampionRoulette/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) // Windows versions without automatic proxy support
        s = WinHttpOpen(L"LoLChampionRoulette/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                        WINHTTP_NO_PROXY_BYPASS, 0);
    if (s) {
        WinHttpSetTimeouts(s, 8000, 8000, 15000, 20000);
        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
        protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
        if (!WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
            protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
            WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
        }
    }
    session_ = s;
}

WinHttpClient::~WinHttpClient() {
    if (session_) WinHttpCloseHandle(static_cast<HINTERNET>(session_));
}

bool WinHttpClient::Get(const std::string& url, std::string& body, std::string& error) {
    body.clear();
    if (!session_) { error = "WinHTTP is unavailable"; return false; }

    std::wstring wurl = Utf8ToWide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {};
    std::wstring path(2048, L'\0');
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path.data();
    uc.dwUrlPathLength = static_cast<DWORD>(path.size() - 1);
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) {
        error = "invalid URL";
        return false;
    }
    path.resize(uc.dwUrlPathLength);

    Handle connect(WinHttpConnect(static_cast<HINTERNET>(session_), host, uc.nPort, 0));
    if (!connect.h) { error = LastError("connect"); return false; }
    Handle request(WinHttpOpenRequest(connect.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!request.h) { error = LastError("request"); return false; }
    DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(request.h, WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof(decompression));

    if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr)) {
        error = LastError("download");
        return false;
    }

    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &size, WINHTTP_NO_HEADER_INDEX);
    if (status != 200) { error = "server answered HTTP " + std::to_string(status); return false; }

    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(request.h, &avail)) { error = LastError("read"); return false; }
        if (avail == 0) break;
        const size_t old = body.size();
        if (old + avail > kMaxBody) { error = "response too large"; return false; }
        body.resize(old + avail);
        DWORD read = 0;
        if (!WinHttpReadData(request.h, body.data() + old, avail, &read)) { error = LastError("read"); return false; }
        body.resize(old + read);
    }
    return true;
}

} // namespace lol::win
