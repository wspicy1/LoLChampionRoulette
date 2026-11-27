// LiveTracking.h - parses data from the League Client's local API (LCU) into game results and rank snapshots.
//
// The platform layer (Platform/LiveService) talks to the client; everything here is pure and testable.
// Endpoints used:
//   GET /lol-gameflow/v1/gameflow-phase                               -> "ChampSelect", "InProgress", "EndOfGame", ...
//   GET /lol-end-of-game/v1/eog-stats-block                           -> result screen of the game that just ended
//   GET /lol-match-history/v1/products/lol/current-summoner/matches   -> fallback when the result screen was missed
//   GET /lol-ranked/v1/current-ranked-stats                           -> tier / division / LP per queue
#pragma once

#include "Json.h"

#include <cstdint>
#include <optional>
#include <string>

namespace lol {

struct FinishedGame {
    int64_t gameId = 0;
    std::string championKey; // numeric Data Dragon key, e.g. "103" (Ahri)
    bool win = false;
    bool remake = false;      // ended by early surrender / remake: no result is registered
    bool countable = true;    // false for custom games, practice tool, tutorials
    int64_t endedAtMs = 0;    // unix ms when the game ended (0 = unknown)
    std::string queue;        // queue type or id, informational
};

struct RankSnapshot {
    std::string tier;     // IRON ... CHALLENGER
    std::string division; // IV..I, "" for apex tiers
    int lp = 0;
};

std::optional<FinishedGame> ParseEndOfGame(const Json& eogStatsBlock);
std::optional<FinishedGame> ParseLatestMatch(const Json& matchHistory);
// queue: "SOLO" (RANKED_SOLO_5x5) or "FLEX" (RANKED_FLEX_SR). Returns nothing when unranked in that queue.
std::optional<RankSnapshot> ParseRankedStats(const Json& rankedStats, const std::string& queue);

// "2026-11-27T00:05:00Z" -> unix ms (0 on parse failure)
int64_t IsoUtcToUnixMs(const std::string& iso);

} // namespace lol
