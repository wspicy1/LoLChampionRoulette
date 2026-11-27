#include "SaveStore.h"

#include <chrono>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace lol {

bool ReadTextFile(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return !f.bad();
}

bool WriteFileAtomic(const fs::path& p, const std::string& data, std::string* error) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) { if (error) *error = "cannot open " + tmp.u8string() + " for writing"; return false; }
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
        f.flush();
        if (!f) { if (error) *error = "write to " + tmp.u8string() + " failed (disk full?)"; return false; }
    }
#ifdef _WIN32
    if (!MoveFileExW(tmp.wstring().c_str(), p.wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        if (error) *error = "could not replace " + p.u8string() + " (error " + std::to_string(GetLastError()) + ")";
        fs::remove(tmp, ec);
        return false;
    }
#else
    fs::rename(tmp, p, ec);
    if (ec) { if (error) *error = ec.message(); fs::remove(tmp, ec); return false; }
#endif
    return true;
}

SaveStore::SaveStore(fs::path dataDir) : dir_(std::move(dataDir)) {}

namespace {
bool TryParse(const fs::path& p, Json& out) {
    std::string text;
    if (!ReadTextFile(p, text) || text.empty()) return false;
    out = Json::parse(text, nullptr, /*allow_exceptions=*/false);
    return !out.is_discarded() && out.is_object();
}
} // namespace

AppState SaveStore::Load(LoadReport& report) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    const fs::path main = SavePath();
    const fs::path bak = dir_ / "save.json.bak";

    Json j;
    if (fs::exists(main, ec)) {
        if (TryParse(main, j)) return AppStateFromJson(j, &report.warnings);
        // corrupt: move it aside so the user (or support) can inspect it, then fall back
        const auto stamp = std::chrono::duration_cast<std::chrono::seconds>(
                               std::chrono::system_clock::now().time_since_epoch()).count();
        fs::path q = dir_ / ("save.corrupt-" + std::to_string(stamp) + ".json");
        fs::rename(main, q, ec);
        report.quarantinedFile = q.filename().u8string();
        report.warnings.push_back("save.json was unreadable and was moved to " + report.quarantinedFile);
    }
    if (fs::exists(bak, ec) && TryParse(bak, j)) {
        report.recoveredFromBackup = true;
        report.warnings.push_back("restored data from save.json.bak");
        return AppStateFromJson(j, &report.warnings);
    }
    report.firstRun = report.quarantinedFile.empty();
    return AppState{};
}

bool SaveStore::Save(const AppState& state, std::string* error) {
    const fs::path main = SavePath();
    std::error_code ec;
    // keep the last good save as a backup before replacing it
    if (fs::exists(main, ec)) fs::copy_file(main, dir_ / "save.json.bak", fs::copy_options::overwrite_existing, ec);
    return WriteFileAtomic(main, ToJson(state).dump(2), error);
}

} // namespace lol
