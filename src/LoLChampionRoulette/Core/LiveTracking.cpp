#include "LiveTracking.h"

#include "AppState.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace lol {

namespace {
int64_t JInt64(const Json& j, const char* key, int64_t fallback = 0) {
    if (!j.is_object()) return fallback;
    auto it = j.find(key);
    if (it == j.end()) return fallback;
    if (it->is_number_integer() || it->is_number_unsigned()) return it->get<int64_t>();
    if (it->is_number_float()) return static_cast<int64_t>(it->get<double>());
    if (it->is_string()) {
        try { return std::stoll(it->get<std::string>()); } catch (...) { return fallback; }
    }
    return fallback;
}

bool IsUncountable(const std::string& gameType, const std::string& gameMode, int64_t queueId) {
    return gameType == "CUSTOM_GAME" || gameType == "TUTORIAL_GAME" || gameMode == "PRACTICETOOL" || gameMode == "TUTORIAL" ||
           queueId == 0 || queueId == 3100 /* custom */ || (queueId >= 2000 && queueId <= 2020) /* tutorials */;
}

std::string KeyFromChampionId(const Json& j, const char* key) {
    const int64_t id = JInt64(j, key, 0);
    return id > 0 ? std::to_string(id) : std::string();
}
} // namespace

std::optional<FinishedGame> ParseEndOfGame(const Json& eog) {
    if (!eog.is_object() || !eog.contains("localPlayer") || !eog["localPlayer"].is_object()) return std::nullopt;
    const Json& me = eog["localPlayer"];
    FinishedGame g;
    g.gameId = JInt64(eog, "gameId");
    g.championKey = KeyFromChampionId(me, "championId");
    if (g.gameId <= 0 || g.championKey.empty()) return std::nullopt;

    // Who won: the player's team entry is the most reliable signal, the per-player WIN/LOSE stat the fallback.
    bool known = false;
    if (eog.contains("teams") && eog["teams"].is_array()) {
        for (const auto& t : eog["teams"]) {
            if (JBool(t, "isPlayerTeam")) { g.win = JBool(t, "isWinningTeam"); known = true; break; }
        }
    }
    if (!known && me.contains("stats") && me["stats"].is_object()) {
        const Json& st = me["stats"];
        if (JInt64(st, "WIN") > 0) { g.win = true; known = true; }
        else if (JInt64(st, "LOSE") > 0) { g.win = false; known = true; }
    }
    if (!known) return std::nullopt;

    const int64_t length = JInt64(eog, "gameLength"); // seconds
    g.remake = JBool(eog, "gameEndedInEarlySurrender") || JBool(me, "gameEndedInEarlySurrender") || (length > 0 && length < 210);
    g.countable = !IsUncountable(JStr(eog, "gameType"), JStr(eog, "gameMode"), JInt64(eog, "queueId", -1));
    g.queue = JStr(eog, "queueType");
    g.endedAtMs = 0; // the result screen belongs to the game that just ended
    return g;
}

std::optional<FinishedGame> ParseLatestMatch(const Json& history) {
    // shape: { "games": { "games": [ { gameId, gameCreation, gameDuration, queueId, gameType, gameMode,
    //                                  participants: [ { championId, stats: { win, gameEndedInEarlySurrender } } ] } ] } }
    const Json* games = nullptr;
    if (history.is_object() && history.contains("games")) {
        const Json& g1 = history["games"];
        if (g1.is_object() && g1.contains("games") && g1["games"].is_array()) games = &g1["games"];
        else if (g1.is_array()) games = &g1;
    }
    if (!games || games->empty()) return std::nullopt;
    // the newest game has the largest creation time
    const Json* newest = nullptr;
    for (const auto& g : *games)
        if (!newest || JInt64(g, "gameCreation") > JInt64(*newest, "gameCreation")) newest = &g;
    const Json& game = *newest;
    if (!game.contains("participants") || !game["participants"].is_array() || game["participants"].empty()) return std::nullopt;
    const Json& p = game["participants"][0]; // the current summoner's own history only lists them
    FinishedGame out;
    out.gameId = JInt64(game, "gameId");
    out.championKey = KeyFromChampionId(p, "championId");
    if (out.gameId <= 0 || out.championKey.empty() || !p.contains("stats") || !p["stats"].contains("win")) return std::nullopt;
    out.win = JBool(p["stats"], "win");
    const int64_t duration = JInt64(game, "gameDuration"); // seconds
    out.remake = JBool(p["stats"], "gameEndedInEarlySurrender") || (duration > 0 && duration < 210);
    out.countable = !IsUncountable(JStr(game, "gameType"), JStr(game, "gameMode"), JInt64(game, "queueId", -1));
    const int64_t created = JInt64(game, "gameCreation");
    out.endedAtMs = created > 0 ? created + duration * 1000 : 0;
    out.queue = std::to_string(JInt64(game, "queueId", -1));
    return out;
}

std::optional<RankSnapshot> ParseRankedStats(const Json& ranked, const std::string& queue) {
    const std::string want = queue == "FLEX" ? "RANKED_FLEX_SR" : "RANKED_SOLO_5x5";
    const Json* entry = nullptr;
    if (ranked.is_object() && ranked.contains("queueMap") && ranked["queueMap"].is_object() && ranked["queueMap"].contains(want))
        entry = &ranked["queueMap"][want];
    if (!entry && ranked.is_object() && ranked.contains("queues") && ranked["queues"].is_array())
        for (const auto& q : ranked["queues"])
            if (JStr(q, "queueType") == want) { entry = &q; break; }
    if (!entry) return std::nullopt;

    RankSnapshot r;
    r.tier = JStr(*entry, "tier");
    std::transform(r.tier.begin(), r.tier.end(), r.tier.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    const auto& tiers = RankTiers();
    if (std::find(tiers.begin(), tiers.end(), r.tier) == tiers.end()) return std::nullopt; // unranked / placements
    r.division = IsApexTier(r.tier) ? "" : JStr(*entry, "division");
    if (!IsApexTier(r.tier) && !IsValidDivision(r.division)) return std::nullopt;
    r.lp = static_cast<int>(std::clamp<int64_t>(JInt64(*entry, "leaguePoints"), 0, MaxLpFor(r.tier)));
    return r;
}

int64_t IsoUtcToUnixMs(const std::string& iso) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
    if (std::sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) return 0;
    // days from civil (Howard Hinnant)
    y -= mo <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = static_cast<unsigned>((153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int64_t days = static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
    return ((days * 24 + h) * 60 + mi) * 60000LL + s * 1000LL;
}

} // namespace lol
