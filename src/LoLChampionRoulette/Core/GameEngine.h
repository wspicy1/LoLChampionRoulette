// GameEngine.h - all gameplay rules. The UI only ever asks; the engine decides.
#pragma once

#include "AppState.h"
#include "GameData.h"

#include <cstdint>
#include <map>
#include <utility>
#include <random>
#include <set>
#include <stdexcept>
#include <string>

namespace lol {

// Error raised for any request that breaks a rule. `code` is stable and machine-readable.
class GameError : public std::runtime_error {
public:
    GameError(std::string code, const std::string& message) : std::runtime_error(message), code_(std::move(code)) {}
    const std::string& code() const { return code_; }

private:
    std::string code_;
};

struct ResultOutcome {
    std::string result;       // "win" | "loss"
    std::string championId;
    std::string championName;
    bool tokenEarned = false;
    bool blacklisted = false;
};

// Probability of one champion being rolled (Smart RNG aware).
struct ChampionOdds {
    const Champion* champion = nullptr;
    double chance = 0.0;  // 0..1, sums to 1 over a pool
    double weight = 0.0;  // relative weight before normalisation
    int lastSeen = -1;    // matches since this champion was last rolled (0 = last match), -1 = never
};

class GameEngine {
public:
    explicit GameEngine(AppState& state, uint64_t seed = 0);

    // Champion/item data arrive asynchronously; the engine refuses data-dependent actions until then.
    void SetData(const ChampionDatabase* champions, const ItemDatabase* items);
    bool DataReady() const { return champions_ && items_ && !champions_->Empty(); }

    // laneCode: "RANDOM" or a lane code. Ignored when autofill protection is on.
    const Match& Spin(const std::string& laneCode);
    const Match& RerollAutofill();                                  // = RerollChampion("autofill")
    const Match& RerollChampion(const std::string& which);           // "main" | "autofill"; max kMaxChampionRerolls per match
    const Match& RerollBuild(const std::string& which);           // "main" | "autofill"
    const Match& RerollItemSlot(const std::string& which, int slot);
    ResultOutcome ReportResult(const std::string& result, const std::string& played);
    void Resurrect(const std::string& championId);
    void SetRank(const std::string& tier, const std::string& division, int lp);
    void UpdateSettings(const Json& patch);
    void Reset(const std::string& what); // "history" | "blacklist" | "streak" | "all"

    // Champions that may currently be rolled for a lane (not blacklisted, not excluded).
    std::vector<const Champion*> AvailableFor(Lane lane, const std::set<std::string>& exclude = {}) const;

    // ---- Smart RNG ----------------------------------------------------------------
    // Pure mode: every available champion is equally likely.
    // Smart mode: no back-to-back repeats, a cooldown for recently rolled champions that
    // fades over `window` matches, and a boost for champions not seen for a long time.
    double ChampionWeight(int lastSeen) const;
    // Odds for every rollable champion of a lane, sorted by chance (highest first).
    std::vector<ChampionOdds> Odds(Lane lane, const std::set<std::string>& exclude = {}) const;
    // Odds for "RANDOM" (lane chosen first, weighted towards lanes you haven't had lately) or a lane code.
    std::vector<ChampionOdds> OddsForChoice(const std::string& laneCode) const;
    // Probability of each lane when rolling with Random Lane.
    std::vector<std::pair<Lane, double>> LaneOdds() const;

    const AppState& State() const { return state_; }

private:
    const Champion* PickChampion(Lane lane, const std::set<std::string>& exclude, double* chance = nullptr);
    std::map<std::string, int> ChampionRecency() const;
    std::map<Lane, int> LaneRecency() const;
    Pick MakePick(const Champion& c, Lane lane);
    std::vector<std::string> GenerateBuild(const std::string& championId, Lane lane);
    Pick& PickFor(Match& m, const std::string& which);
    Match& RequirePending();
    void RequireData() const;
    template <class T> const T* RandomOf(const std::vector<const T*>& v);

    AppState& state_;
    const ChampionDatabase* champions_ = nullptr;
    const ItemDatabase* items_ = nullptr;
    std::mt19937_64 rng_;
};

} // namespace lol
