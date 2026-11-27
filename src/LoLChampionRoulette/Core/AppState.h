// AppState.h - everything that is persisted to disk, plus strict (de)serialization.
#pragma once

#include "GameData.h"
#include "Json.h"
#include "Lanes.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lol {

constexpr int kSaveSchemaVersion = 1;
constexpr int kWinsPerToken = 3;
constexpr size_t kMaxHistory = 500;
constexpr int kMaxChampionRerolls = 3; // champion rerolls allowed per match (main + autofill combined)

struct Settings {
    bool animations = true;
    bool sound = true;
    double volume = 0.6;            // 0..1
    bool randomItems = true;
    Lane mainLane = Lane::Mid;
    bool autofillEnabled = false;
    Lane autofillLane = Lane::Support;
    GameMode gameMode = GameMode::SummonersRift;
    std::string laneChoice = "RANDOM"; // last lane picked in the lane selector: RANDOM or a lane code
    bool smartRng = true;              // weighted randomness (see GameEngine::ChampionWeight)
    std::string rngStrength = "NORMAL"; // LIGHT | NORMAL | STRONG
    std::string language = "en";        // en | tr | de (UI language and Data Dragon locale)
    bool blacklistEnabled = true;       // off: losses don't blacklist and the blacklist is ignored when rolling
    bool liveTracking = true;           // register wins/losses automatically from the League client
    bool liveRankSync = true;           // copy tier/division/LP from the League client
    std::string rankQueue = "SOLO";     // SOLO | FLEX - which ranked queue the widget follows
};

// Data Dragon locale for a UI language code.
std::string DataDragonLocale(const std::string& language);
bool IsSupportedLanguage(const std::string& language);

struct RankInfo {
    std::string tier = "IRON";   // IRON ... CHALLENGER
    std::string division = "IV"; // IV, III, II, I, or "" for apex tiers
    int lp = 0;
};

struct Progress {
    int winStreak = 0;
    int bestStreak = 0;
    int tokens = 0;
    int tokensEarned = 0;
    int tokensSpent = 0;
    int totalWins = 0;
    int totalLosses = 0;
};

struct BlacklistEntry {
    std::string championId;
    std::string name;
    std::string addedAt; // ISO-8601 UTC
    std::string matchId;
};

struct Pick {
    std::string championId;
    std::string name;
    Lane lane = Lane::Top;
    std::vector<std::string> items; // item ids, empty when random items were off
    double chance = 0.0;            // probability this champion had of being rolled (0..1, 0 = unknown)
};

struct Match {
    std::string id;
    std::string createdAt;
    std::string resolvedAt;
    bool autofill = false;
    Pick main;
    std::optional<Pick> off;      // the autofill-lane champion
    std::string played;           // "main" | "autofill" | "" while pending
    std::string result = "pending"; // "pending" | "win" | "loss"
    bool tokenEarned = false;
    bool blacklisted = false;
    int rerolls = 0;              // champion rerolls used in this match
};

struct AppState {
    Settings settings;
    RankInfo rank;
    Progress progress;
    std::vector<BlacklistEntry> blacklist;
    std::vector<Match> history; // oldest first
    Json window = Json::object(); // saved window placement (host-owned, opaque to the core)
    std::vector<int64_t> trackedGameIds; // League games already processed by live tracking (newest last, capped)

    Match* PendingMatch();
    const Match* PendingMatch() const;
    bool IsBlacklisted(const std::string& championId) const;
    // True when the champion may not be rolled (blacklisted and the blacklist system is enabled).
    bool IsBanned(const std::string& championId) const { return settings.blacklistEnabled && IsBlacklisted(championId); }
};

// Rank helpers shared by validation and the UI payload.
const std::vector<std::string>& RankTiers();
bool IsApexTier(const std::string& tier);
bool IsValidDivision(const std::string& d);
int MaxLpFor(const std::string& tier);

Json ToJson(const AppState& s);
// Lenient loader: keeps every valid field, repairs or drops invalid ones and reports what it fixed.
AppState AppStateFromJson(const Json& j, std::vector<std::string>* warnings = nullptr);

std::string NowIsoUtc();

} // namespace lol
