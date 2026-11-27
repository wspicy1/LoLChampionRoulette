#include "GameEngine.h"

#include <algorithm>
#include <chrono>

namespace lol {

namespace {
// Champions who cannot buy boots in-game.
bool CanBuyBoots(const std::string& championId) { return championId != "Cassiopeia"; }

std::string NewMatchId(std::mt19937_64& rng) {
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count();
    return "m" + std::to_string(ms) + "-" + std::to_string(rng() % 100000);
}
} // namespace

GameEngine::GameEngine(AppState& state, uint64_t seed) : state_(state) {
    if (seed == 0) {
        std::random_device rd;
        seed = (static_cast<uint64_t>(rd()) << 32) ^ rd() ^
               static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    }
    rng_.seed(seed);
}

void GameEngine::SetData(const ChampionDatabase* champions, const ItemDatabase* items) {
    champions_ = champions;
    items_ = items;
}

void GameEngine::RequireData() const {
    if (!DataReady())
        throw GameError("DATA_NOT_READY", "Champion data is not loaded yet. Connect to the internet once so it can be downloaded.");
}

Match& GameEngine::RequirePending() {
    Match* m = state_.PendingMatch();
    if (!m) throw GameError("NO_ACTIVE_MATCH", "There is no active match. Roll a champion first.");
    return *m;
}

template <class T> const T* GameEngine::RandomOf(const std::vector<const T*>& v) {
    if (v.empty()) return nullptr;
    std::uniform_int_distribution<size_t> d(0, v.size() - 1);
    return v[d(rng_)];
}

std::vector<const Champion*> GameEngine::AvailableFor(Lane lane, const std::set<std::string>& exclude) const {
    std::vector<const Champion*> out;
    if (!champions_) return out;
    for (const auto& c : champions_->All()) {
        if (!MaskHas(c.lanes, lane)) continue;
        if (state_.IsBanned(c.id)) continue; // blacklist is absolute (while the blacklist system is on)
        if (exclude.count(c.id)) continue;
        out.push_back(&c);
    }
    return out;
}

// ------------------------------------------------------------------ Smart RNG

namespace {
struct RngParams {
    int window;        // matches until a rolled champion is back to normal odds
    double floor;      // weight right after the cooldown starts (k = 1)
    double neverBoost; // weight of a champion that was never rolled
    double maxLongBoost; // extra weight for champions unseen far beyond the window
};
RngParams ParamsFor(const std::string& strength) {
    if (strength == "LIGHT") return {5, 0.40, 1.25, 0.15};
    if (strength == "STRONG") return {20, 0.05, 2.00, 0.75};
    return {10, 0.15, 1.50, 0.40};
}
} // namespace

std::map<std::string, int> GameEngine::ChampionRecency() const {
    std::map<std::string, int> seen;
    int k = 0;
    for (auto it = state_.history.rbegin(); it != state_.history.rend(); ++it, ++k) {
        seen.emplace(it->main.championId, k); // emplace keeps the most recent occurrence
        if (it->off) seen.emplace(it->off->championId, k);
    }
    return seen;
}

std::map<Lane, int> GameEngine::LaneRecency() const {
    std::map<Lane, int> seen;
    int k = 0;
    for (auto it = state_.history.rbegin(); it != state_.history.rend(); ++it, ++k) seen.emplace(it->main.lane, k);
    return seen;
}

double GameEngine::ChampionWeight(int lastSeen) const {
    if (!state_.settings.smartRng) return 1.0;
    const RngParams p = ParamsFor(state_.settings.rngStrength);
    if (lastSeen < 0) return p.neverBoost;
    if (lastSeen == 0) return 0.0; // never the same champion twice in a row
    if (lastSeen < p.window) return p.floor + (1.0 - p.floor) * static_cast<double>(lastSeen - 1) / (p.window - 1);
    return 1.0 + std::min(p.maxLongBoost, static_cast<double>(lastSeen - p.window) / (p.window * 4.0));
}

std::vector<ChampionOdds> GameEngine::Odds(Lane lane, const std::set<std::string>& exclude) const {
    std::vector<ChampionOdds> out;
    const auto recency = ChampionRecency();
    double total = 0.0;
    for (const Champion* c : AvailableFor(lane, exclude)) {
        ChampionOdds o;
        o.champion = c;
        auto it = recency.find(c->id);
        o.lastSeen = it == recency.end() ? -1 : it->second;
        o.weight = ChampionWeight(o.lastSeen);
        total += o.weight;
        out.push_back(o);
    }
    if (total <= 0.0) { // e.g. the only available champion was rolled last match: fall back to uniform
        for (auto& o : out) o.weight = 1.0;
        total = static_cast<double>(out.size());
    }
    for (auto& o : out) o.chance = total > 0.0 ? o.weight / total : 0.0;
    std::stable_sort(out.begin(), out.end(), [](const ChampionOdds& a, const ChampionOdds& b) { return a.chance > b.chance; });
    return out;
}

std::vector<std::pair<Lane, double>> GameEngine::LaneOdds() const {
    std::vector<std::pair<Lane, double>> out;
    const auto recency = LaneRecency();
    double total = 0.0;
    for (Lane l : kAllLanes) {
        if (AvailableFor(l).empty()) continue;
        double w = 1.0;
        if (state_.settings.smartRng) {
            auto it = recency.find(l);
            const int k = it == recency.end() ? -1 : it->second;
            w = k < 0 ? 1.2 : k == 0 ? 0.4 : k == 1 ? 0.7 : 1.0;
        }
        out.emplace_back(l, w);
        total += w;
    }
    for (auto& [l, w] : out) w = total > 0.0 ? w / total : 0.0;
    return out;
}

std::vector<ChampionOdds> GameEngine::OddsForChoice(const std::string& laneCode) const {
    if (laneCode != "RANDOM") {
        auto lane = LaneFromCode(laneCode);
        if (!lane) throw GameError("INVALID_ARGUMENT", "Unknown lane '" + laneCode + "'.");
        return Odds(*lane);
    }
    // P(champion) = sum over lanes of P(lane) * P(champion | lane)
    std::map<std::string, ChampionOdds> merged;
    for (const auto& [lane, laneChance] : LaneOdds()) {
        for (const auto& o : Odds(lane)) {
            auto& m = merged[o.champion->id];
            m.champion = o.champion;
            m.lastSeen = o.lastSeen;
            m.weight = o.weight;
            m.chance += laneChance * o.chance;
        }
    }
    std::vector<ChampionOdds> out;
    for (auto& [id, o] : merged) out.push_back(o);
    std::stable_sort(out.begin(), out.end(), [](const ChampionOdds& a, const ChampionOdds& b) { return a.chance > b.chance; });
    return out;
}

const Champion* GameEngine::PickChampion(Lane lane, const std::set<std::string>& exclude, double* chance) {
    const auto odds = Odds(lane, exclude);
    if (odds.empty()) return nullptr;
    std::vector<double> weights;
    weights.reserve(odds.size());
    for (const auto& o : odds) weights.push_back(o.chance);
    std::discrete_distribution<size_t> d(weights.begin(), weights.end());
    const ChampionOdds& pick = odds[d(rng_)];
    if (chance) *chance = pick.chance;
    return pick.champion;
}

std::vector<std::string> GameEngine::GenerateBuild(const std::string& championId, Lane lane) {
    std::vector<std::string> build;
    if (!items_) return build;
    const GameMode mode = state_.settings.gameMode;
    auto take = [&](ItemCategory cat) {
        auto pool = items_->Pool(cat, mode);
        pool.erase(std::remove_if(pool.begin(), pool.end(),
                                  [&](const Item* i) { return std::find(build.begin(), build.end(), i->id) != build.end(); }),
                   pool.end());
        if (const Item* it = RandomOf(pool)) { build.push_back(it->id); return true; }
        return false;
    };
    if (CanBuyBoots(championId)) take(ItemCategory::Boots);
    if (lane == Lane::Support && mode == GameMode::SummonersRift) take(ItemCategory::Support);
    while (build.size() < 6 && take(ItemCategory::Legendary)) {}
    return build;
}

Pick GameEngine::MakePick(const Champion& c, Lane lane) {
    Pick p;
    p.championId = c.id;
    p.name = c.name;
    p.lane = lane;
    if (state_.settings.randomItems) p.items = GenerateBuild(c.id, lane);
    return p;
}

Pick& GameEngine::PickFor(Match& m, const std::string& which) {
    if (which == "main" || which.empty()) return m.main;
    if (which == "autofill") {
        if (!m.off) throw GameError("NOT_AUTOFILL", "This match has no autofill champion.");
        return *m.off;
    }
    throw GameError("INVALID_ARGUMENT", "Unknown pick '" + which + "'. Expected 'main' or 'autofill'.");
}

// ------------------------------------------------------------------ actions

const Match& GameEngine::Spin(const std::string& laneCode) {
    RequireData();
    if (state_.PendingMatch())
        throw GameError("RESULT_REQUIRED", "Register the result of your current match (I WON / I LOST) before rolling again.");

    Match m;
    const Settings& st = state_.settings;
    if (st.autofillEnabled) {
        double mainChance = 0, offChance = 0;
        const Champion* main = PickChampion(st.mainLane, {}, &mainChance);
        if (!main)
            throw GameError("POOL_EMPTY", "Every " + LaneToDisplay(st.mainLane) + " champion is blacklisted. Resurrect one to keep playing that lane.");
        const Champion* off = PickChampion(st.autofillLane, {main->id}, &offChance);
        if (!off)
            throw GameError("POOL_EMPTY", "Every " + LaneToDisplay(st.autofillLane) + " champion is blacklisted. Resurrect one or change your autofill lane.");
        m.autofill = true;
        m.main = MakePick(*main, st.mainLane);
        m.off = MakePick(*off, st.autofillLane);
        m.main.chance = mainChance;
        m.off->chance = offChance;
    } else {
        Lane lane;
        double laneChance = 1.0;
        if (laneCode == "RANDOM") {
            const auto lanes = LaneOdds();
            if (lanes.empty()) throw GameError("POOL_EMPTY", "Every champion is blacklisted. Resurrect one to continue.");
            std::vector<double> w;
            for (const auto& lo : lanes) w.push_back(lo.second);
            std::discrete_distribution<size_t> d(w.begin(), w.end());
            const auto& chosen = lanes[d(rng_)];
            lane = chosen.first;
            laneChance = chosen.second;
        } else if (auto l = LaneFromCode(laneCode)) {
            lane = *l;
        } else {
            throw GameError("INVALID_ARGUMENT", "Unknown lane '" + laneCode + "'.");
        }
        double champChance = 0;
        const Champion* c = PickChampion(lane, {}, &champChance);
        if (!c)
            throw GameError("POOL_EMPTY", "Every " + LaneToDisplay(lane) + " champion is blacklisted. Resurrect one or pick another lane.");
        m.main = MakePick(*c, lane);
        m.main.chance = laneChance * champChance;
        state_.settings.laneChoice = laneCode;
    }
    m.id = NewMatchId(rng_);
    m.createdAt = NowIsoUtc();
    m.result = "pending";
    state_.history.push_back(std::move(m));
    if (state_.history.size() > kMaxHistory)
        state_.history.erase(state_.history.begin(), state_.history.begin() + (state_.history.size() - kMaxHistory));
    return state_.history.back();
}

const Match& GameEngine::RerollAutofill() { return RerollChampion("autofill"); }

const Match& GameEngine::RerollChampion(const std::string& which, const std::string& laneCode) {
    RequireData();
    Match& m = RequirePending();
    if (which == "autofill" && (!m.autofill || !m.off))
        throw GameError("NOT_AUTOFILL", "This match was not rolled with Autofill Protection.");
    Pick& p = PickFor(m, which);
    if (m.rerolls >= kMaxChampionRerolls)
        throw GameError("NO_REROLLS", "You have used all " + std::to_string(kMaxChampionRerolls) + " champion rerolls for this match.");
    Lane lane = p.lane;
    if (!laneCode.empty()) {
        auto l = LaneFromCode(laneCode);
        if (!l) throw GameError("INVALID_ARGUMENT", "Unknown lane '" + laneCode + "'.");
        const Pick* other = which == "autofill" ? &m.main : (m.off ? &*m.off : nullptr);
        if (other && other->lane == *l)
            throw GameError("LANE_TAKEN", "Your other champion already plays " + LaneToDisplay(*l) + ".");
        lane = *l;
    }
    std::set<std::string> exclude = {m.main.championId};
    if (m.off) exclude.insert(m.off->championId);
    double chance = 0;
    const Champion* c = PickChampion(lane, exclude, &chance);
    if (!c) throw GameError("POOL_EMPTY", "No other " + LaneToDisplay(lane) + " champion is available.");
    p = MakePick(*c, lane);
    p.chance = chance;
    m.rerolls++;
    return m;
}

const Match& GameEngine::RerollBuild(const std::string& which) {
    RequireData();
    Match& m = RequirePending();
    Pick& p = PickFor(m, which);
    p.items = GenerateBuild(p.championId, p.lane);
    if (p.items.empty()) throw GameError("NO_ITEMS", "No items are available for the selected game mode.");
    return m;
}

const Match& GameEngine::RerollItemSlot(const std::string& which, int slot) {
    RequireData();
    Match& m = RequirePending();
    Pick& p = PickFor(m, which);
    if (slot < 0 || slot >= static_cast<int>(p.items.size()))
        throw GameError("INVALID_ARGUMENT", "Item slot " + std::to_string(slot + 1) + " does not exist.");

    const Item* current = items_->Find(p.items[slot]);
    const ItemCategory cat = current ? current->category : ItemCategory::Legendary;
    auto pool = items_->Pool(cat, state_.settings.gameMode);
    pool.erase(std::remove_if(pool.begin(), pool.end(),
                              [&](const Item* i) {
                                  if (std::find(p.items.begin(), p.items.end(), i->id) != p.items.end()) return true;
                                  // never re-roll into the same item under a different id
                                  for (const auto& id : p.items)
                                      if (const Item* o = items_->Find(id); o && o->name == i->name) return true;
                                  return false;
                              }),
               pool.end());
    const Item* next = RandomOf(pool);
    if (!next) throw GameError("NO_ITEMS", "There is no other item available for this slot.");
    p.items[slot] = next->id;
    return m;
}

ResultOutcome GameEngine::ReportResult(const std::string& result, const std::string& played) {
    if (result != "win" && result != "loss")
        throw GameError("INVALID_RESULT", "Match result must be 'win' or 'loss'.");
    Match& m = RequirePending();

    std::string who = played.empty() ? "main" : played;
    if (who != "main" && who != "autofill") throw GameError("INVALID_ARGUMENT", "Played champion must be 'main' or 'autofill'.");
    if (m.autofill && played.empty())
        throw GameError("PLAYED_REQUIRED", "Choose which champion you actually played (main lane or autofill) before registering the result.");
    if (!m.autofill && who == "autofill") throw GameError("NOT_AUTOFILL", "This match has no autofill champion.");

    const Pick& p = who == "autofill" ? *m.off : m.main;
    ResultOutcome out;
    out.result = result;
    out.championId = p.championId;
    out.championName = p.name;

    Progress& pr = state_.progress;
    if (result == "win") {
        pr.totalWins++;
        pr.winStreak++;
        pr.bestStreak = std::max(pr.bestStreak, pr.winStreak);
        if (pr.winStreak % kWinsPerToken == 0) {
            pr.tokens++;
            pr.tokensEarned++;
            out.tokenEarned = true;
        }
    } else {
        pr.totalLosses++;
        pr.winStreak = 0; // tokens are never removed
        if (state_.settings.blacklistEnabled && !state_.IsBlacklisted(p.championId)) {
            state_.blacklist.push_back({p.championId, p.name, NowIsoUtc(), m.id});
            out.blacklisted = true;
        }
    }
    m.result = result;
    m.played = who;
    m.resolvedAt = NowIsoUtc();
    m.tokenEarned = out.tokenEarned;
    m.blacklisted = out.blacklisted;
    return out;
}

void GameEngine::Resurrect(const std::string& championId) {
    auto it = std::find_if(state_.blacklist.begin(), state_.blacklist.end(),
                           [&](const BlacklistEntry& b) { return b.championId == championId; });
    if (it == state_.blacklist.end()) throw GameError("NOT_BLACKLISTED", "That champion is not on the blacklist.");
    if (state_.progress.tokens <= 0)
        throw GameError("NO_TOKENS", "You have no Resurrection Tokens. Win 3 games in a row to earn one.");
    state_.blacklist.erase(it);
    state_.progress.tokens--;
    state_.progress.tokensSpent++;
}

void GameEngine::SetRank(const std::string& tier, const std::string& division, int lp) {
    const auto& tiers = RankTiers();
    if (std::find(tiers.begin(), tiers.end(), tier) == tiers.end())
        throw GameError("INVALID_ARGUMENT", "Unknown rank '" + tier + "'.");
    std::string div = division;
    if (IsApexTier(tier)) div.clear();
    else if (!IsValidDivision(div)) throw GameError("INVALID_ARGUMENT", "Division must be IV, III, II or I.");
    if (lp < 0 || lp > MaxLpFor(tier))
        throw GameError("INVALID_ARGUMENT", "LP must be between 0 and " + std::to_string(MaxLpFor(tier)) + ".");
    state_.rank = {tier, div, lp};
}

void GameEngine::UpdateSettings(const Json& patch) {
    if (!patch.is_object()) throw GameError("INVALID_ARGUMENT", "Settings must be an object.");
    Settings next = state_.settings;
    auto needBool = [&](const std::string& k) {
        if (!patch[k].is_boolean()) throw GameError("INVALID_ARGUMENT", "Setting '" + k + "' must be true or false.");
        return patch[k].get<bool>();
    };
    auto needLane = [&](const std::string& k) {
        if (!patch[k].is_string()) throw GameError("INVALID_ARGUMENT", "Setting '" + k + "' must be a lane.");
        auto l = LaneFromCode(patch[k].get<std::string>());
        if (!l) throw GameError("INVALID_ARGUMENT", "Unknown lane for '" + k + "'.");
        return *l;
    };
    for (auto it = patch.begin(); it != patch.end(); ++it) {
        const std::string& k = it.key();
        if (k == "animations") next.animations = needBool(k);
        else if (k == "sound") next.sound = needBool(k);
        else if (k == "randomItems") next.randomItems = needBool(k);
        else if (k == "autofillEnabled") next.autofillEnabled = needBool(k);
        else if (k == "mainLane") next.mainLane = needLane(k);
        else if (k == "autofillLane") next.autofillLane = needLane(k);
        else if (k == "volume") {
            if (!it->is_number()) throw GameError("INVALID_ARGUMENT", "Volume must be a number.");
            next.volume = std::clamp(it->get<double>(), 0.0, 1.0);
        } else if (k == "gameMode") {
            GameMode gm;
            if (!it->is_string() || !GameModeFromCode(it->get<std::string>(), gm))
                throw GameError("INVALID_ARGUMENT", "Game mode must be SR or ARAM.");
            next.gameMode = gm;
        } else if (k == "smartRng") {
            next.smartRng = needBool(k);
        } else if (k == "rngStrength") {
            const std::string v = it->is_string() ? it->get<std::string>() : "";
            if (v != "LIGHT" && v != "NORMAL" && v != "STRONG")
                throw GameError("INVALID_ARGUMENT", "RNG strength must be LIGHT, NORMAL or STRONG.");
            next.rngStrength = v;
        } else if (k == "blacklistEnabled") {
            next.blacklistEnabled = needBool(k);
        } else if (k == "language") {
            const std::string v = it->is_string() ? it->get<std::string>() : "";
            if (!IsSupportedLanguage(v)) throw GameError("INVALID_ARGUMENT", "Language must be en, tr or de.");
            next.language = v;
        } else if (k == "liveTracking") {
            next.liveTracking = needBool(k);
        } else if (k == "liveRankSync") {
            next.liveRankSync = needBool(k);
        } else if (k == "rankQueue") {
            const std::string v = it->is_string() ? it->get<std::string>() : "";
            if (v != "SOLO" && v != "FLEX") throw GameError("INVALID_ARGUMENT", "Rank queue must be SOLO or FLEX.");
            next.rankQueue = v;
        } else if (k == "laneChoice") {
            if (!it->is_string()) throw GameError("INVALID_ARGUMENT", "laneChoice must be a string.");
            const std::string v = it->get<std::string>();
            if (v != "RANDOM" && !LaneFromCode(v)) throw GameError("INVALID_ARGUMENT", "Unknown lane '" + v + "'.");
            next.laneChoice = v;
        } else {
            throw GameError("INVALID_ARGUMENT", "Unknown setting '" + k + "'.");
        }
    }
    if (next.mainLane == next.autofillLane)
        throw GameError("INVALID_ARGUMENT", "Your autofill lane must be different from your main lane.");

    const bool itemsTurnedOn = next.randomItems && !state_.settings.randomItems;
    const bool modeChanged = next.gameMode != state_.settings.gameMode;
    state_.settings = next;

    // keep the active match consistent with the new item settings
    if (DataReady()) {
        if (Match* m = state_.PendingMatch()) {
            auto refresh = [&](Pick& p) {
                if ((itemsTurnedOn && p.items.empty()) || (modeChanged && next.randomItems))
                    p.items = GenerateBuild(p.championId, p.lane);
            };
            refresh(m->main);
            if (m->off) refresh(*m->off);
        }
    }
}

LiveOutcome GameEngine::ApplyFinishedGame(const FinishedGame& game) {
    LiveOutcome out;
    if (!state_.settings.liveTracking) { out.status = "disabled"; return out; }
    auto& seen = state_.trackedGameIds;
    if (std::find(seen.begin(), seen.end(), game.gameId) != seen.end()) { out.status = "duplicate"; return out; }
    seen.push_back(game.gameId);
    if (seen.size() > 100) seen.erase(seen.begin(), seen.begin() + static_cast<std::ptrdiff_t>(seen.size() - 100));

    const Champion* c = champions_ ? champions_->FindByKey(game.championKey) : nullptr;
    out.championName = c ? c->name : "#" + game.championKey;
    if (!game.countable) { out.status = "ignored_queue"; return out; }
    if (game.remake) { out.status = "remake"; return out; }
    Match* m = state_.PendingMatch();
    if (!m) { out.status = "no_match"; return out; }
    if (game.endedAtMs > 0 && game.endedAtMs < IsoUtcToUnixMs(m->createdAt)) { out.status = "too_old"; return out; }
    std::string played;
    if (c && m->main.championId == c->id) played = "main";
    else if (c && m->off && m->off->championId == c->id) played = "autofill";
    if (played.empty()) { out.status = "champion_mismatch"; return out; }
    out.result = ReportResult(game.win ? "win" : "loss", m->autofill ? played : "");
    out.status = "registered";
    return out;
}

bool GameEngine::ApplyRankSnapshot(const RankSnapshot& r) {
    if (!state_.settings.liveRankSync) return false;
    const RankInfo& cur = state_.rank;
    if (cur.tier == r.tier && cur.division == r.division && cur.lp == r.lp) return false;
    SetRank(r.tier, r.division, r.lp);
    return true;
}

void GameEngine::Reset(const std::string& what) {
    if (what == "history") {
        state_.history.clear();
    } else if (what == "blacklist") {
        state_.blacklist.clear();
    } else if (what == "streak") {
        state_.progress.winStreak = 0;
    } else if (what == "all") {
        Json window = state_.window;
        const std::string language = state_.settings.language;
        state_ = AppState{};
        state_.window = window;                  // window placement is not "application data"
        state_.settings.language = language;     // keep the UI in the language the user is reading
    } else {
        throw GameError("INVALID_ARGUMENT", "Unknown reset target '" + what + "'.");
    }
}

} // namespace lol
