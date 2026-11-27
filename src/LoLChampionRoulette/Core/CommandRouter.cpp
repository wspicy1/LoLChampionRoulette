#include "CommandRouter.h"

#include <algorithm>

namespace lol {

namespace {
constexpr size_t kMaxMessageBytes = 64 * 1024;

std::string ArgString(const Json& args, const char* key, bool required = true, size_t maxLen = 64) {
    if (!args.contains(key) || args[key].is_null()) {
        if (required) throw GameError("INVALID_ARGUMENT", std::string("Missing argument '") + key + "'.");
        return {};
    }
    if (!args[key].is_string()) throw GameError("INVALID_ARGUMENT", std::string("Argument '") + key + "' must be a string.");
    std::string v = args[key].get<std::string>();
    if (v.size() > maxLen) throw GameError("INVALID_ARGUMENT", std::string("Argument '") + key + "' is too long.");
    return v;
}

int ArgInt(const Json& args, const char* key) {
    if (!args.contains(key) || !args[key].is_number_integer())
        throw GameError("INVALID_ARGUMENT", std::string("Argument '") + key + "' must be a whole number.");
    const long long v = args[key].get<long long>();
    if (v < -1000000 || v > 1000000) throw GameError("INVALID_ARGUMENT", std::string("Argument '") + key + "' is out of range.");
    return static_cast<int>(v);
}

const char* CategoryCode(ItemCategory c) {
    switch (c) {
    case ItemCategory::Boots: return "boots";
    case ItemCategory::Support: return "support";
    default: return "legendary";
    }
}
} // namespace

CommandRouter::CommandRouter(GameEngine& engine, SaveFn save) : engine_(engine), save_(std::move(save)) {}

void CommandRouter::SetData(std::shared_ptr<ChampionDatabase> champions, std::shared_ptr<ItemDatabase> items) {
    champions_ = std::move(champions);
    items_ = std::move(items);
    engine_.SetData(champions_.get(), items_.get());
}

void CommandRouter::Persist() {
    std::string err;
    if (save_ && !save_(err)) lastSaveError_ = err.empty() ? "unknown error" : err;
    else lastSaveError_.clear();
}

Json CommandRouter::HandleRaw(const std::string& message) {
    if (message.size() > kMaxMessageBytes)
        return {{"type", "response"}, {"id", nullptr}, {"ok", false}, {"error", {{"code", "BAD_REQUEST"}, {"message", "Message too large."}}}};
    Json req = Json::parse(message, nullptr, false);
    if (req.is_discarded())
        return {{"type", "response"}, {"id", nullptr}, {"ok", false}, {"error", {{"code", "BAD_REQUEST"}, {"message", "Message is not valid JSON."}}}};
    return Handle(req);
}

Json CommandRouter::Handle(const Json& req) {
    Json id = nullptr;
    try {
        if (!req.is_object()) throw GameError("BAD_REQUEST", "Request must be an object.");
        if (req.contains("id") && (req["id"].is_number_integer() || (req["id"].is_string() && req["id"].get<std::string>().size() <= 64)))
            id = req["id"];
        if (!req.contains("cmd") || !req["cmd"].is_string()) throw GameError("BAD_REQUEST", "Request has no command.");
        Json args = req.contains("args") ? req["args"] : Json::object();
        if (args.is_null()) args = Json::object();
        if (!args.is_object()) throw GameError("BAD_REQUEST", "Request arguments must be an object.");
        Json data = Dispatch(req["cmd"].get<std::string>(), args);
        return {{"type", "response"}, {"id", id}, {"ok", true}, {"data", data}};
    } catch (const GameError& e) {
        return {{"type", "response"}, {"id", id}, {"ok", false}, {"error", {{"code", e.code()}, {"message", e.what()}}}};
    } catch (const std::exception& e) {
        return {{"type", "response"}, {"id", id}, {"ok", false}, {"error", {{"code", "INTERNAL"}, {"message", std::string("Unexpected error: ") + e.what()}}}};
    }
}

Json CommandRouter::Dispatch(const std::string& cmd, const Json& args) {
    if (cmd == "getState") return {{"state", StatePayload()}};
    if (cmd == "getCatalog") return CatalogPayload();
    if (cmd == "getOdds") {
        const std::string lane = ArgString(args, "lane", false, 16);
        const std::string choice = lane.empty() ? "RANDOM" : lane;
        Json champs = Json::array();
        for (const auto& o : engine_.OddsForChoice(choice))
            champs.push_back({{"id", o.champion->id}, {"name", o.champion->name}, {"image", o.champion->imageFile},
                              {"chance", o.chance}, {"weight", o.weight}, {"lastSeen", o.lastSeen}});
        Json lanes = Json::array();
        if (choice == "RANDOM")
            for (const auto& [l, c] : engine_.LaneOdds()) lanes.push_back({{"lane", LaneToCode(l)}, {"chance", c}});
        return {{"lane", choice}, {"smart", engine_.State().settings.smartRng}, {"champions", champs}, {"lanes", lanes}};
    }

    if (cmd == "spin") {
        const std::string lane = ArgString(args, "lane", false, 16);
        const Match& m = engine_.Spin(lane.empty() ? "RANDOM" : lane);
        Persist();
        return {{"match", MatchToJson(m)}, {"state", StatePayload()}};
    }
    if (cmd == "rerollChampion") {
        const std::string which = ArgString(args, "which", false, 16);
        engine_.RerollChampion(which.empty() ? "main" : which, ArgString(args, "lane", false, 16));
        Persist();
        return {{"state", StatePayload()}};
    }
    if (cmd == "rerollAutofill") {
        engine_.RerollAutofill();
        Persist();
        return {{"state", StatePayload()}};
    }
    if (cmd == "rerollBuild") {
        engine_.RerollBuild(ArgString(args, "which", false, 16));
        Persist();
        return {{"state", StatePayload()}};
    }
    if (cmd == "rerollItem") {
        engine_.RerollItemSlot(ArgString(args, "which", false, 16), ArgInt(args, "slot"));
        Persist();
        return {{"state", StatePayload()}};
    }
    if (cmd == "reportResult") {
        ResultOutcome o = engine_.ReportResult(ArgString(args, "result", true, 8), ArgString(args, "played", false, 16));
        Persist();
        return {{"outcome",
                 {{"result", o.result}, {"championId", o.championId}, {"championName", o.championName},
                  {"tokenEarned", o.tokenEarned}, {"blacklisted", o.blacklisted}}},
                {"state", StatePayload()}};
    }
    if (cmd == "resurrect") {
        engine_.Resurrect(ArgString(args, "championId", true, 64));
        Persist();
        return {{"state", StatePayload()}};
    }
    if (cmd == "setRank") {
        engine_.SetRank(ArgString(args, "tier", true, 16), ArgString(args, "division", false, 4), ArgInt(args, "lp"));
        Persist();
        return {{"state", StatePayload()}};
    }
    if (cmd == "updateSettings") {
        if (!args.contains("patch")) throw GameError("INVALID_ARGUMENT", "Missing argument 'patch'.");
        const Settings before = engine_.State().settings;
        engine_.UpdateSettings(args["patch"]);
        Persist();
        if (settingsHook_) settingsHook_(before, engine_.State().settings);
        return {{"state", StatePayload()}};
    }
    if (cmd == "reset") {
        const Settings before = engine_.State().settings;
        engine_.Reset(ArgString(args, "target", true, 16));
        Persist();
        if (settingsHook_) settingsHook_(before, engine_.State().settings);
        return {{"state", StatePayload()}};
    }
    auto host = host_.find(cmd);
    if (host != host_.end()) return host->second(args);
    throw GameError("UNKNOWN_COMMAND", "Unknown command '" + cmd + "'.");
}

Json CommandRouter::HandleLiveEvent(const std::string& kind, const Json& payload) {
    Json events = Json::array();
    auto pushState = [&] { events.push_back({{"name", "state"}, {"data", {{"state", StatePayload()}}}}); };
    if (kind == "status") {
        const bool connected = JBool(payload, "connected");
        const std::string phase = JStr(payload, "phase");
        if (connected != live_.connected || phase != live_.phase) {
            live_.connected = connected;
            live_.phase = phase;
            pushState();
        }
        return events;
    }
    if (kind == "eog" || kind == "history") {
        if (!engine_.DataReady()) return events;
        const auto game = kind == "eog" ? ParseEndOfGame(payload) : ParseLatestMatch(payload);
        if (!game) return events;
        const LiveOutcome o = engine_.ApplyFinishedGame(*game);
        if (o.status == "duplicate" || o.status == "disabled") return events;
        Persist(); // the processed game id is remembered even when nothing was registered
        if (o.status == "registered" || o.status == "champion_mismatch" || o.status == "remake") {
            Json data = {{"status", o.status}, {"championName", o.championName}, {"win", game->win}};
            if (o.status == "registered")
                data["outcome"] = {{"result", o.result.result}, {"championId", o.result.championId}, {"championName", o.result.championName},
                                   {"tokenEarned", o.result.tokenEarned}, {"blacklisted", o.result.blacklisted}};
            events.push_back({{"name", "liveResult"}, {"data", data}});
            pushState();
        }
        return events;
    }
    if (kind == "ranked") {
        const auto rank = ParseRankedStats(payload, engine_.State().settings.rankQueue);
        if (rank && engine_.ApplyRankSnapshot(*rank)) {
            Persist();
            events.push_back({{"name", "rankSynced"}, {"data", {{"tier", rank->tier}, {"division", rank->division}, {"lp", rank->lp}}}});
            pushState();
        }
        return events;
    }
    return events;
}

Json CommandRouter::PickToJson(const Pick& p) const {
    const Champion* c = champions_ ? champions_->Find(p.championId) : nullptr;
    Json j = {{"championId", p.championId}, {"name", c ? c->name : p.name}, {"lane", LaneToCode(p.lane)}, {"laneName", LaneToDisplay(p.lane)}};
    j["title"] = c ? c->title : "";
    j["tags"] = c ? c->tags : std::vector<std::string>{};
    j["image"] = c ? c->imageFile : p.championId + ".png";
    j["known"] = c != nullptr;
    j["chance"] = p.chance;
    Json items = Json::array();
    for (const auto& id : p.items) {
        const Item* it = items_ ? items_->Find(id) : nullptr;
        items.push_back({{"id", id},
                         {"name", it ? it->name : "Item " + id},
                         {"plaintext", it ? it->plaintext : ""},
                         {"gold", it ? it->goldTotal : 0},
                         {"category", it ? CategoryCode(it->category) : "legendary"}});
    }
    j["items"] = items;
    return j;
}

Json CommandRouter::MatchToJson(const Match& m) const {
    Json j = {{"id", m.id},         {"createdAt", m.createdAt}, {"resolvedAt", m.resolvedAt}, {"autofill", m.autofill},
              {"main", PickToJson(m.main)}, {"played", m.played}, {"result", m.result},
              {"tokenEarned", m.tokenEarned}, {"blacklisted", m.blacklisted},
              {"rerolls", m.rerolls}, {"maxRerolls", kMaxChampionRerolls}};
    j["off"] = m.off ? PickToJson(*m.off) : Json(nullptr);
    return j;
}

Json CommandRouter::StatePayload() const {
    const AppState& s = engine_.State();
    Json j;
    const Settings& st = s.settings;
    j["settings"] = {{"animations", st.animations},
                     {"sound", st.sound},
                     {"volume", st.volume},
                     {"randomItems", st.randomItems},
                     {"mainLane", LaneToCode(st.mainLane)},
                     {"autofillEnabled", st.autofillEnabled},
                     {"autofillLane", LaneToCode(st.autofillLane)},
                     {"gameMode", GameModeToCode(st.gameMode)},
                     {"laneChoice", st.laneChoice},
                     {"smartRng", st.smartRng},
                     {"rngStrength", st.rngStrength},
                     {"language", st.language},
                     {"blacklistEnabled", st.blacklistEnabled},
                     {"liveTracking", st.liveTracking},
                     {"liveRankSync", st.liveRankSync},
                     {"rankQueue", st.rankQueue}};
    j["live"] = {{"connected", live_.connected}, {"phase", live_.phase}};
    j["rank"] = {{"tier", s.rank.tier}, {"division", s.rank.division}, {"lp", s.rank.lp}, {"apex", IsApexTier(s.rank.tier)}};
    const Progress& p = s.progress;
    j["progress"] = {{"winStreak", p.winStreak},     {"bestStreak", p.bestStreak},   {"tokens", p.tokens},
                     {"tokensEarned", p.tokensEarned}, {"tokensSpent", p.tokensSpent}, {"totalWins", p.totalWins},
                     {"totalLosses", p.totalLosses}, {"streakProgress", p.winStreak % kWinsPerToken},
                     {"winsPerToken", kWinsPerToken}};

    Json bl = Json::array();
    for (auto it = s.blacklist.rbegin(); it != s.blacklist.rend(); ++it) {
        const Champion* c = champions_ ? champions_->Find(it->championId) : nullptr;
        bl.push_back({{"championId", it->championId}, {"name", c ? c->name : it->name}, {"title", c ? c->title : ""},
                      {"addedAt", it->addedAt}, {"image", c ? c->imageFile : it->championId + ".png"}});
    }
    j["blacklist"] = bl;

    Json hist = Json::array();
    for (auto it = s.history.rbegin(); it != s.history.rend(); ++it) hist.push_back(MatchToJson(*it)); // newest first
    j["history"] = hist;

    const Match* pending = s.PendingMatch();
    j["pendingMatchId"] = pending ? Json(pending->id) : Json(nullptr);
    j["lastMatch"] = s.history.empty() ? Json(nullptr) : MatchToJson(s.history.back());

    Json lanes = Json::object();
    for (Lane l : kAllLanes) lanes[LaneToCode(l)] = engine_.AvailableFor(l).size();
    j["laneAvailability"] = lanes;

    j["data"] = {{"phase", status_.phase},   {"version", status_.version}, {"source", status_.source}, {"locale", status_.locale},
                 {"offline", status_.offline}, {"error", status_.error},    {"warnings", status_.warnings},
                 {"championCount", champions_ ? champions_->Size() : 0}};
    j["saveError"] = lastSaveError_;
    j["notices"] = notices_;
    return j;
}

Json CommandRouter::CatalogPayload() const {
    Json champs = Json::array();
    if (champions_) {
        for (const auto& c : champions_->All()) {
            Json lanes = Json::array();
            for (Lane l : MaskToLanes(c.lanes)) lanes.push_back(LaneToCode(l));
            champs.push_back({{"id", c.id}, {"name", c.name}, {"title", c.title}, {"tags", c.tags}, {"lanes", lanes}, {"image", c.imageFile}});
        }
    }
    return {{"version", status_.version}, {"locale", status_.locale}, {"champions", champs}};
}

} // namespace lol
