#include "WinUtil.h"

#include "WebView2Include.h"

#include <shellapi.h>
#include <shlobj.h>

#include <ctime>
#include <fstream>
#include <mutex>

namespace fs = std::filesystem;

namespace lol::win {

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

fs::path ExeDirectory() {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) return fs::current_path();
        if (n < buf.size()) { buf.resize(n); break; }
        buf.resize(buf.size() * 2);
    }
    return fs::path(buf).parent_path();
}

fs::path AppDataDirectory() {
    wchar_t buf[MAX_PATH] = {};
    fs::path base;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, nullptr, SHGFP_TYPE_CURRENT, buf)))
        base = buf;
    else
        base = ExeDirectory();
    fs::path dir = base / L"LoLChampionRoulette";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

fs::path FindWebDirectory() {
    std::error_code ec;
    fs::path dir = ExeDirectory();
    for (int i = 0; i < 5 && !dir.empty(); ++i) {
        if (fs::exists(dir / L"web" / L"index.html", ec)) return dir / L"web";
        const fs::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    return ExeDirectory() / L"web";
}

namespace {
std::mutex g_logMutex;
fs::path g_logFile;
} // namespace

void InitLog(const fs::path& file) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    g_logFile = file;
    std::error_code ec;
    if (fs::exists(file, ec) && fs::file_size(file, ec) > 1024 * 1024) fs::remove(file, ec);
}

void Log(const std::string& line) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_logFile.empty()) return;
    std::ofstream f(g_logFile, std::ios::app);
    if (!f) return;
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tm);
    f << stamp << "  " << line << "\n";
}

void OpenInShell(const std::wstring& target) {
    ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

} // namespace lol::win
