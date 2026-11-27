#include "AppState.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <set>

namespace lol {

Match* AppState::PendingMatch() {
    for (auto it = history.rbegin(); it != history.rend(); ++it)
        if (it->result == "pending") return &*it;
    return nullptr;
}
const Match* AppState::PendingMatch() const { return const_cast<AppState*>(this)->PendingMatch(); }

bool AppState::IsBlacklisted(const std::string& championId) const {
    return std::any_of(blacklist.begin(), blacklist.end(),
                       [&](const BlacklistEntry& b) { return b.championId == championId; });
}

std::string DataDragonLocale(const std::string& language) {
    if (language == "tr") return "tr_TR";
    if (language == "de") return "de_DE";
    return "en_US";
}
bool IsSupportedLanguage(const std::string& l) { return l == "en" || l == "tr" || l == "de"; }

const std::vector<std::string>& RankTiers() {
    static const std::vector<std::string> tiers = {"IRON",    "BRONZE",  "SILVER", "GOLD",        "PLATINUM",
                                                   "EMERALD", "DIAMOND", "MASTER", "GRANDMASTER", "CHALLENGER"};
    return tiers;
}
bool IsApexTier(const std::string& t) { return t == "MASTER" || t == "GRANDMASTER" || t == "CHALLENGER"; }
bool IsValidDivision(const std::string& d) { return d == "IV" || d == "III" || d == "II" || d == "I"; }
int MaxLpFor(const std::string& tier) { return IsApexTier(tier) ? 9999 : 100; }

std::string NowIsoUtc() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const std::time_t t = system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

// ------------------------------------------------------------------ serialization

namespace {
Json PickToJson(const Pick& p) {
    return Json{{"championId", p.championId}, {"name", p.name}, {"lane", LaneToCode(p.lane)}, {"items", p.items}, {"chance", p.chance}};
}

bool PickFromJson(const Json& j, Pick& p) {
    if (!j.is_object()) return false;
    p.championId = JStr(j, "championId");
    p.name = JStr(j, "name", p.championId);
    auto lane = LaneFromCode(JStr(j, "lane"));
    if (p.championId.empty() || !lane) return false;
    p.lane = *lane;
    p.items.clear();
    if (j.contains("items") && j["items"].is_array())
        for (const auto& v : j["items"])
            if (v.is_string() && p.items.size() < 6) p.items.push_back(v.get<std::string>());
    p.chance = (j.contains("chance") && j["chance"].is_number()) ? std::clamp(j["chance"].get<double>(), 0.0, 1.0) : 0.0;
    return true;
}

int ClampInt(long long v, int lo, int hi) { return static_cast<int>(std::max<long long>(lo, std::min<long long>(hi, v))); }
} // namespace

Json ToJson(const AppState& s) {
    Json j;
    j["schemaVersion"] = kSaveSchemaVersion;
    j["settings"] = {
        {"animations", s.settings.animations},
        {"sound", s.settings.sound},
        {"volume", s.settings.volume},
        {"randomItems", s.settings.randomItems},
        {"mainLane", LaneToCode(s.settings.mainLane)},
        {"autofillEnabled", s.settings.autofillEnabled},
        {"autofillLane", LaneToCode(s.settings.autofillLane)},
        {"gameMode", GameModeToCode(s.settings.gameMode)},
        {"laneChoice", s.settings.laneChoice},
        {"smartRng", s.settings.smartRng},
        {"rngStrength", s.settings.rngStrength},
        {"language", s.settings.language},
        {"blacklistEnabled", s.settings.blacklistEnabled},
        {"liveTracking", s.settings.liveTracking},
        {"liveRankSync", s.settings.liveRankSync},
        {"rankQueue", s.settings.rankQueue},
    };
    j["rank"] = {{"tier", s.rank.tier}, {"division", s.rank.division}, {"lp", s.rank.lp}};
    j["progress"] = {
        {"winStreak", s.progress.winStreak},     {"bestStreak", s.progress.bestStreak},
        {"tokens", s.progress.tokens},           {"tokensEarned", s.progress.tokensEarned},
        {"tokensSpent", s.progress.tokensSpent}, {"totalWins", s.progress.totalWins},
        {"totalLosses", s.progress.totalLosses},
    };
    Json bl = Json::array();
    for (const auto& b : s.blacklist)
        bl.push_back({{"championId", b.championId}, {"name", b.name}, {"addedAt", b.addedAt}, {"matchId", b.matchId}});
    j["blacklist"] = bl;
    Json hist = Json::array();
    for (const auto& m : s.history) {
        Json mj = {{"id", m.id},         {"createdAt", m.createdAt},     {"resolvedAt", m.resolvedAt},
                   {"autofill", m.autofill}, {"main", PickToJson(m.main)}, {"played", m.played},
                   {"result", m.result}, {"tokenEarned", m.tokenEarned}, {"blacklisted", m.blacklisted},
                   {"rerolls", m.rerolls}};
        mj["off"] = m.off ? PickToJson(*m.off) : Json(nullptr);
        hist.push_back(mj);
    }
    j["history"] = hist;
    j["window"] = s.window.is_object() ? s.window : Json::object();
    j["trackedGameIds"] = s.trackedGameIds;
    return j;
}

AppState AppStateFromJson(const Json& j, std::vector<std::string>* warnings) {
    auto warn = [&](const std::string& w) { if (warnings) warnings->push_back(w); };
    AppState s;
    if (!j.is_object()) { warn("save data is not an object; using defaults"); return s; }

    if (j.contains("settings") && j["settings"].is_object()) {
        const Json& st = j["settings"];
        s.settings.animations = JBool(st, "animations", true);
        s.settings.sound = JBool(st, "sound", true);
        if (st.contains("volume") && st["volume"].is_number())
            s.settings.volume = std::clamp(st["volume"].get<double>(), 0.0, 1.0);
        s.settings.randomItems = JBool(st, "randomItems", true);
        s.settings.autofillEnabled = JBool(st, "autofillEnabled", false);
        if (auto l = LaneFromCode(JStr(st, "mainLane"))) s.settings.mainLane = *l;
        if (auto l = LaneFromCode(JStr(st, "autofillLane"))) s.settings.autofillLane = *l;
        if (s.settings.autofillLane == s.settings.mainLane) {
            s.settings.autofillLane = s.settings.mainLane == Lane::Support ? Lane::Top : Lane::Support;
            warn("autofill lane equalled main lane; repaired");
        }
        GameMode gm;
        if (GameModeFromCode(JStr(st, "gameMode", "SR"), gm)) s.settings.gameMode = gm;
        const std::string lc = JStr(st, "laneChoice", "RANDOM");
        s.settings.laneChoice = (lc == "RANDOM" || LaneFromCode(lc)) ? lc : "RANDOM";
        s.settings.smartRng = JBool(st, "smartRng", true);
        const std::string rs = JStr(st, "rngStrength", "NORMAL");
        s.settings.rngStrength = (rs == "LIGHT" || rs == "NORMAL" || rs == "STRONG") ? rs : "NORMAL";
        const std::string lang = JStr(st, "language", "en");
        s.settings.language = IsSupportedLanguage(lang) ? lang : "en";
        s.settings.blacklistEnabled = JBool(st, "blacklistEnabled", true);
        s.settings.liveTracking = JBool(st, "liveTracking", true);
        s.settings.liveRankSync = JBool(st, "liveRankSync", true);
        s.settings.rankQueue = JStr(st, "rankQueue", "SOLO") == "FLEX" ? "FLEX" : "SOLO";
    }

    if (j.contains("rank") && j["rank"].is_object()) {
        const Json& r = j["rank"];
        const std::string tier = JStr(r, "tier", "IRON");
        const auto& tiers = RankTiers();
        if (std::find(tiers.begin(), tiers.end(), tier) != tiers.end()) {
            s.rank.tier = tier;
            const std::string div = JStr(r, "division", "IV");
            s.rank.division = IsApexTier(tier) ? "" : (IsValidDivision(div) ? div : "IV");
            s.rank.lp = ClampInt(JInt(r, "lp", 0), 0, MaxLpFor(tier));
        } else {
            warn("unknown rank tier '" + tier + "'; reset");
        }
    }

    if (j.contains("progress") && j["progress"].is_object()) {
        const Json& p = j["progress"];
        s.progress.winStreak = ClampInt(JInt(p, "winStreak"), 0, 1000000);
        s.progress.bestStreak = std::max(s.progress.winStreak, ClampInt(JInt(p, "bestStreak"), 0, 1000000));
        s.progress.tokens = ClampInt(JInt(p, "tokens"), 0, 1000000);
        s.progress.tokensEarned = ClampInt(JInt(p, "tokensEarned"), 0, 1000000);
        s.progress.tokensSpent = ClampInt(JInt(p, "tokensSpent"), 0, 1000000);
        s.progress.totalWins = ClampInt(JInt(p, "totalWins"), 0, 1000000);
        s.progress.totalLosses = ClampInt(JInt(p, "totalLosses"), 0, 1000000);
    }

    std::set<std::string> seen;
    if (j.contains("blacklist") && j["blacklist"].is_array()) {
        for (const auto& b : j["blacklist"]) {
            BlacklistEntry e;
            e.championId = JStr(b, "championId");
            if (e.championId.empty() || !seen.insert(e.championId).second) { warn("dropped invalid/duplicate blacklist entry"); continue; }
            e.name = JStr(b, "name", e.championId);
            e.addedAt = JStr(b, "addedAt");
            e.matchId = JStr(b, "matchId");
            s.blacklist.push_back(std::move(e));
        }
    }

    bool pendingSeen = false;
    if (j.contains("history") && j["history"].is_array()) {
        const Json& h = j["history"];
        // iterate newest-first so that only the most recent pending match survives
        std::vector<Match> rev;
        for (auto it = h.rbegin(); it != h.rend(); ++it) {
            const Json& mj = *it;
            Match m;
            m.id = JStr(mj, "id");
            if (m.id.empty() || !mj.contains("main") || !PickFromJson(mj["main"], m.main)) { warn("dropped invalid history entry"); continue; }
            m.createdAt = JStr(mj, "createdAt");
            m.resolvedAt = JStr(mj, "resolvedAt");
            m.autofill = JBool(mj, "autofill");
            if (m.autofill && mj.contains("off")) {
                Pick off;
                if (PickFromJson(mj["off"], off)) m.off = off;
            }
            if (m.autofill && !m.off) m.autofill = false;
            m.result = JStr(mj, "result", "pending");
            if (m.result != "pending" && m.result != "win" && m.result != "loss") m.result = "pending";
            m.played = JStr(mj, "played");
            if (m.result == "pending") {
                m.played.clear();
                if (pendingSeen) { warn("older pending match closed as unresolved"); continue; }
                pendingSeen = true;
            } else if (m.played != "main" && m.played != "autofill") {
                m.played = "main";
            }
            if (m.played == "autofill" && !m.off) m.played = "main";
            m.tokenEarned = JBool(mj, "tokenEarned");
            m.blacklisted = JBool(mj, "blacklisted");
            m.rerolls = static_cast<int>(std::clamp<long long>(JInt(mj, "rerolls", 0), 0, kMaxChampionRerolls));
            rev.push_back(std::move(m));
            if (rev.size() >= kMaxHistory) break;
        }
        s.history.assign(rev.rbegin(), rev.rend());
    }

    if (j.contains("window") && j["window"].is_object()) s.window = j["window"];
    if (j.contains("trackedGameIds") && j["trackedGameIds"].is_array())
        for (const auto& v : j["trackedGameIds"])
            if (v.is_number_integer() && s.trackedGameIds.size() < 100) s.trackedGameIds.push_back(v.get<int64_t>());
    return s;
}

} // namespace lol
