#include "DataDragon.h"

#include "SaveStore.h"

namespace fs = std::filesystem;

namespace lol {

DataDragonService::DataDragonService(fs::path cacheDir, IHttpClient* http, std::string locale)
    : dir_(std::move(cacheDir)), http_(http), locale_(std::move(locale)) {}

bool DataDragonService::IsValidVersion(const std::string& v) {
    if (v.empty() || v.size() > 24) return false;
    for (char c : v)
        if (!((c >= '0' && c <= '9') || c == '.')) return false;
    return v.front() != '.' && v.back() != '.';
}

namespace {
bool ParseJson(const std::string& text, Json& out) {
    out = Json::parse(text, nullptr, false);
    return !out.is_discarded();
}

bool BuildDatabases(const Json& champ, const Json& item, GameDataBundle& out, std::string& why) {
    try {
        auto c = std::make_shared<ChampionDatabase>();
        c->LoadFromDataDragon(champ);
        auto i = std::make_shared<ItemDatabase>();
        i->LoadFromDataDragon(item);
        out.champions = std::move(c);
        out.items = std::move(i);
        return true;
    } catch (const std::exception& e) {
        why = e.what();
        return false;
    }
}
} // namespace

bool DataDragonService::LoadFromCache(GameDataBundle& out, std::string& why) {
    std::string metaText, champText, itemText;
    Json meta, champ, item;
    if (!ReadTextFile(dir_ / "meta.json", metaText) || !ParseJson(metaText, meta)) { why = "no cached data"; return false; }
    if (!ReadTextFile(dir_ / "champion.json", champText) || !ParseJson(champText, champ)) { why = "cached champion data is missing or damaged"; return false; }
    if (!ReadTextFile(dir_ / "item.json", itemText) || !ParseJson(itemText, item)) { why = "cached item data is missing or damaged"; return false; }
    const std::string version = JStr(meta, "version");
    if (!IsValidVersion(version)) { why = "cached data has no valid version"; return false; }
    if (!BuildDatabases(champ, item, out, why)) return false;
    out.version = version;
    return true;
}

GameDataBundle DataDragonService::Load() {
    GameDataBundle out;
    out.locale = locale_;
    std::error_code ec;
    fs::create_directories(dir_, ec);

    std::string cachedVersion;
    {
        std::string metaText;
        Json meta;
        if (ReadTextFile(dir_ / "meta.json", metaText) && ParseJson(metaText, meta)) cachedVersion = JStr(meta, "version");
    }

    // 1) ask Data Dragon for the newest patch
    std::string latest, body, err;
    if (http_ && http_->Get(std::string(kDataDragonBase) + "/api/versions.json", body, err)) {
        Json versions;
        if (ParseJson(body, versions) && versions.is_array() && !versions.empty() && versions[0].is_string() &&
            IsValidVersion(versions[0].get<std::string>()))
            latest = versions[0].get<std::string>();
        else
            out.warnings.push_back("Data Dragon returned an unexpected version list");
    } else {
        out.offline = true;
        out.warnings.push_back("Could not reach Data Dragon: " + err);
    }

    // 2) already have that patch cached? use it
    if (!latest.empty() && latest == cachedVersion) {
        std::string why;
        if (LoadFromCache(out, why)) { out.ok = true; out.source = "online"; return out; }
        out.warnings.push_back("Cache for " + latest + " unusable (" + why + "); downloading again");
    }

    // 3) download the new patch
    if (!latest.empty()) {
        const std::string base = std::string(kDataDragonBase) + "/cdn/" + latest + "/data/" + locale_ + "/";
        std::string champText, itemText, e1, e2;
        Json champ, item;
        if (http_->Get(base + "champion.json", champText, e1) && http_->Get(base + "item.json", itemText, e2) &&
            ParseJson(champText, champ) && ParseJson(itemText, item)) {
            std::string why;
            if (BuildDatabases(champ, item, out, why)) {
                std::string werr;
                const bool saved = WriteFileAtomic(dir_ / "champion.json", champText, &werr) &&
                                   WriteFileAtomic(dir_ / "item.json", itemText, &werr) &&
                                   WriteFileAtomic(dir_ / "meta.json",
                                                   Json{{"version", latest}, {"locale", locale_}, {"fetchedAt", NowIsoUtc()}}.dump(2), &werr);
                if (!saved) out.warnings.push_back("Could not write the offline cache: " + werr);
                out.ok = true;
                out.version = latest;
                out.source = "online";
                return out;
            }
            out.warnings.push_back("Downloaded data for " + latest + " was invalid: " + why);
        } else {
            out.warnings.push_back("Download of patch " + latest + " failed: " + (e1.empty() ? e2 : e1));
        }
    }

    // 4) fall back to whatever is cached
    std::string why;
    if (LoadFromCache(out, why)) {
        out.ok = true;
        out.source = "cache";
        return out;
    }
    out.ok = false;
    out.error = out.offline
        ? "No internet connection and no cached champion data yet. Connect once so the champion and item data can be downloaded."
        : "Champion data could not be downloaded (" + why + "). Please try again.";
    return out;
}

} // namespace lol
