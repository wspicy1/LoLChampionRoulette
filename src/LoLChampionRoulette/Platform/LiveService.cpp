#include "LiveService.h"

#include "../Core/Json.h"
#include "WinUtil.h"

#include <tlhelp32.h>
#include <winhttp.h>

#include <chrono>
#include <filesystem>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace lol::win {

namespace {
using Clock = std::chrono::steady_clock;

struct Credentials {
    int port = 0;
    std::string password;
    bool valid() const { return port > 0 && !password.empty(); }
};

std::string Base64(const std::string& in) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    unsigned val = 0;
    int bits = -6;
    for (unsigned char c : in) {
        val = (val << 8) + c;
        bits += 8;
        while (bits >= 0) { out.push_back(tbl[(val >> bits) & 0x3F]); bits -= 6; }
    }
    if (bits > -6) out.push_back(tbl[((val << 8) >> (bits + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

// The client keeps its lockfile open; read it with full sharing.
bool ReadShared(const fs::path& p, std::string& out) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    char buf[512];
    DWORD read = 0;
    const BOOL ok = ReadFile(h, buf, sizeof(buf) - 1, &read, nullptr);
    CloseHandle(h);
    if (!ok || read == 0) return false;
    out.assign(buf, read);
    return true;
}

// lockfile: "LeagueClient:<pid>:<port>:<password>:https"
bool ParseLockfile(const std::string& text, Credentials& c) {
    std::vector<std::string> parts;
    std::string cur;
    for (char ch : text) {
        if (ch == ':') { parts.push_back(cur); cur.clear(); }
        else if (ch != '\r' && ch != '\n') cur += ch;
    }
    parts.push_back(cur);
    if (parts.size() < 5) return false;
    try { c.port = std::stoi(parts[2]); } catch (...) { return false; }
    c.password = parts[3];
    return c.valid() && c.port < 65536;
}

std::vector<fs::path> CandidateFolders() {
    std::vector<fs::path> dirs;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
            if (_wcsicmp(pe.szExeFile, L"LeagueClientUx.exe") != 0 && _wcsicmp(pe.szExeFile, L"LeagueClient.exe") != 0) continue;
            HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
            if (!proc) continue;
            wchar_t path[MAX_PATH * 2];
            DWORD size = static_cast<DWORD>(std::size(path));
            if (QueryFullProcessImageNameW(proc, 0, path, &size)) dirs.push_back(fs::path(path).parent_path());
            CloseHandle(proc);
        }
        CloseHandle(snap);
    }
    dirs.push_back(L"C:\\Riot Games\\League of Legends");
    return dirs;
}

bool FindClient(Credentials& c) {
    std::error_code ec;
    for (const auto& dir : CandidateFolders()) {
        std::string text;
        if (fs::exists(dir / L"lockfile", ec) && ReadShared(dir / L"lockfile", text) && ParseLockfile(text, c)) return true;
    }
    return false;
}

// GET https://127.0.0.1:<port><path>. The client uses a self-signed certificate, so certificate checks are
// relaxed for this loopback-only connection.
bool LcuGet(HINTERNET session, const Credentials& c, const wchar_t* path, std::string& body) {
    body.clear();
    HINTERNET con = WinHttpConnect(session, L"127.0.0.1", static_cast<INTERNET_PORT>(c.port), 0);
    if (!con) return false;
    bool ok = false;
    HINTERNET req = WinHttpOpenRequest(con, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (req) {
        DWORD flags = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID | SECURITY_FLAG_IGNORE_CERT_DATE_INVALID |
                      SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
        WinHttpSetOption(req, WINHTTP_OPTION_SECURITY_FLAGS, &flags, sizeof(flags));
        const std::wstring header = L"Authorization: Basic " + Utf8ToWide(Base64("riot:" + c.password)) + L"\r\nAccept: application/json";
        if (WinHttpSendRequest(req, header.c_str(), static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(req, nullptr)) {
            DWORD status = 0, size = sizeof(status);
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                WINHTTP_NO_HEADER_INDEX);
            for (;;) {
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(req, &avail) || avail == 0 || body.size() > 8 * 1024 * 1024) break;
                const size_t old = body.size();
                body.resize(old + avail);
                DWORD read = 0;
                if (!WinHttpReadData(req, body.data() + old, avail, &read)) break;
                body.resize(old + read);
            }
            ok = status == 200;
        }
        WinHttpCloseHandle(req);
    }
    WinHttpCloseHandle(con);
    return ok;
}
} // namespace

struct LiveService::Shared {
    HWND hwnd = nullptr;
    UINT message = 0;
    std::atomic<bool> enabled{false};
    std::atomic<bool> stop{false};

    void Post(const std::string& kind, std::string body) {
        if (stop) return;
        auto* m = new Message{kind, std::move(body)};
        if (!PostMessageW(hwnd, message, 0, reinterpret_cast<LPARAM>(m))) delete m;
    }

    void Run() {
        HINTERNET session = WinHttpOpen(L"LoLChampionRoulette/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!session) return;
        WinHttpSetTimeouts(session, 1500, 1500, 3000, 4000);

        Credentials creds;
        std::string lastStatus;
        std::string phase;
        bool resultFetched = false;
        auto nextRanked = Clock::now();
        auto nextHistory = Clock::now() + std::chrono::seconds(5);
        std::vector<Clock::time_point> rankedBursts; // extra rank checks right after a game (LP updates are delayed)

        auto postStatus = [&](bool connected, const std::string& p) {
            const std::string s = Json{{"connected", connected}, {"phase", p}}.dump();
            if (s != lastStatus) { lastStatus = s; Post("status", s); }
        };

        while (!stop) {
            if (!enabled) {
                postStatus(false, "");
                creds = {};
                std::this_thread::sleep_for(std::chrono::seconds(2));
                continue;
            }
            if (!creds.valid() && !FindClient(creds)) {
                postStatus(false, "");
                std::this_thread::sleep_for(std::chrono::seconds(4));
                continue;
            }
            std::string body;
            if (!LcuGet(session, creds, L"/lol-gameflow/v1/gameflow-phase", body)) {
                creds = {}; // client closed or restarted with a new port/password
                postStatus(false, "");
                std::this_thread::sleep_for(std::chrono::seconds(3));
                continue;
            }
            Json ph = Json::parse(body, nullptr, false);
            phase = ph.is_string() ? ph.get<std::string>() : "";
            postStatus(true, phase);

            const bool inGame = phase == "GameStart" || phase == "InProgress" || phase == "Reconnect";
            const bool afterGame = phase == "PreEndOfGame" || phase == "EndOfGame" || phase == "WaitingForStats";
            if (inGame || phase == "ChampSelect" || phase == "Matchmaking" || phase == "ReadyCheck") resultFetched = false;

            const auto now = Clock::now();
            if (afterGame && !resultFetched && LcuGet(session, creds, L"/lol-end-of-game/v1/eog-stats-block", body)) {
                Json eog = Json::parse(body, nullptr, false);
                if (!eog.is_discarded() && eog.contains("localPlayer")) {
                    resultFetched = true;
                    Post("eog", body);
                    for (int s : {4, 15, 40, 90}) rankedBursts.push_back(now + std::chrono::seconds(s));
                }
            }
            // fallback for results missed while the app was closed or the result screen was skipped
            if (!inGame && now >= nextHistory) {
                nextHistory = now + std::chrono::seconds(30);
                if (LcuGet(session, creds, L"/lol-match-history/v1/products/lol/current-summoner/matches?begIndex=0&endIndex=1", body))
                    Post("history", body);
            }
            bool rankedDue = now >= nextRanked;
            for (auto it = rankedBursts.begin(); it != rankedBursts.end();) {
                if (now >= *it) { rankedDue = true; it = rankedBursts.erase(it); } else ++it;
            }
            if (rankedDue && !inGame) {
                nextRanked = now + std::chrono::seconds(60);
                if (LcuGet(session, creds, L"/lol-ranked/v1/current-ranked-stats", body)) Post("ranked", body);
            }
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
        WinHttpCloseHandle(session);
    }
};

LiveService::LiveService(HWND window, UINT message) : shared_(std::make_shared<Shared>()) {
    shared_->hwnd = window;
    shared_->message = message;
    std::shared_ptr<Shared> s = shared_;
    std::thread([s] { s->Run(); }).detach(); // never blocks app exit
}

LiveService::~LiveService() { shared_->stop = true; }

void LiveService::SetEnabled(bool enabled) { shared_->enabled = enabled; }

} // namespace lol::win
