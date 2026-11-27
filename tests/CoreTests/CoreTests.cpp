// CoreTests.cpp - self-contained tests for the gameplay core (no test framework needed).
// Build the CoreTests project in Visual Studio and run it; it exits non-zero on failure.
// Fixture data lives in tests/fixtures (Data Dragon-shaped champion.json / item.json).

#include "../../src/LoLChampionRoulette/Core/CommandRouter.h"
#include "../../src/LoLChampionRoulette/Core/DataDragon.h"
#include "../../src/LoLChampionRoulette/Core/GameEngine.h"
#include "../../src/LoLChampionRoulette/Core/LiveTracking.h"
#include "../../src/LoLChampionRoulette/Core/SaveStore.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

using namespace lol;
namespace fs = std::filesystem;

static int g_failures = 0, g_checks = 0;
#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        ++g_checks;                                                                                     \
        if (!(cond)) { ++g_failures; std::cerr << "  FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } \
    } while (0)

template <class F> static std::string ErrorCode(F&& f) {
    try { f(); } catch (const GameError& e) { return e.code(); }
    return "";
}

static fs::path g_fixtures;
static Json LoadFixture(const char* name) {
    std::string text;
    if (!ReadTextFile(g_fixtures / name, text)) { std::cerr << "missing fixture " << name << "\n"; std::exit(2); }
    return Json::parse(text);
}

struct World {
    AppState state;
    ChampionDatabase champs;
    ItemDatabase items;
    GameEngine engine{state, 12345};
    World() {
        champs.LoadFromDataDragon(LoadFixture("champion.json"));
        items.LoadFromDataDragon(LoadFixture("item.json"));
        engine.SetData(&champs, &items);
    }
};

static void TestLaneTable() {
    World w;
    CHECK(w.champs.Size() == 173);
    int fallback = 0;
    for (const auto& c : w.champs.All()) {
        if (c.lanesFromTags) { ++fallback; std::cerr << "  no lane entry for " << c.id << "\n"; }
        CHECK(c.lanes != 0);
    }
    CHECK(fallback == 0);
    for (Lane l : kAllLanes) CHECK(w.engine.AvailableFor(l).size() >= 20);
    CHECK(MaskHas(w.champs.Find("MonkeyKing")->lanes, Lane::Jungle));
    CHECK(LanesFromTags({"Marksman"}) == LaneBit(Lane::Adc));
}

static void TestItemClassification() {
    World w;
    auto names = [&](ItemCategory c, GameMode m) {
        std::set<std::string> s;
        for (auto* i : w.items.Pool(c, m)) s.insert(i->name);
        return s;
    };
    auto boots = names(ItemCategory::Boots, GameMode::SummonersRift);
    CHECK(boots.size() == 7);
    CHECK(!boots.count("Boots"));
    CHECK(!boots.count("Symbiotic Soles (upgraded)"));
    CHECK(names(ItemCategory::Support, GameMode::SummonersRift).size() == 5);
    CHECK(names(ItemCategory::Support, GameMode::Aram).empty());
    auto leg = names(ItemCategory::Legendary, GameMode::SummonersRift);
    CHECK(leg.count("Infinity Edge") && leg.count("Manamune"));
    for (const char* bad : {"Muramana", "Seraph's Embrace", "Draktharr's Shadowcarver", "Kalista's Black Spear", "Health Potion",
                            "Stealth Ward", "Pickaxe", "Doran's Blade", "World Atlas", "Guardian's Horn", "The Golden Spatula"})
        CHECK(!leg.count(bad));
    // duplicate ids with the same name collapse to one entry
    auto aram = w.items.Pool(ItemCategory::Legendary, GameMode::Aram);
    CHECK(std::count_if(aram.begin(), aram.end(), [](const Item* i) { return i->name == "Infinity Edge"; }) == 1);
}

static void TestSpinRules() {
    World w;
    // only one Mid champion left => it is always the one rolled
    for (auto* c : w.engine.AvailableFor(Lane::Mid))
        if (c->id != "Ahri") w.state.blacklist.push_back({c->id, c->name, "", ""});
    for (int i = 0; i < 50; ++i) {
        const Match& m = w.engine.Spin("MID");
        CHECK(m.main.championId == "Ahri");
        CHECK(m.main.lane == Lane::Mid);
        CHECK(ErrorCode([&] { w.engine.Spin("MID"); }) == "RESULT_REQUIRED");
        w.engine.ReportResult("win", "");
    }
    // random lane never returns a blacklisted champion
    for (int i = 0; i < 300; ++i) {
        const Match& m = w.engine.Spin("RANDOM");
        CHECK(!w.state.IsBlacklisted(m.main.championId));
        CHECK(MaskHas(w.champs.Find(m.main.championId)->lanes, m.main.lane));
        w.engine.ReportResult("win", "");
    }
    w.state.blacklist.push_back({"Ahri", "Ahri", "", ""});
    CHECK(ErrorCode([&] { w.engine.Spin("MID"); }) == "POOL_EMPTY");
    CHECK(ErrorCode([&] { w.engine.Spin("FEED"); }) == "INVALID_ARGUMENT");
}

static void TestStreakTokensBlacklist() {
    World w;
    auto play = [&](const char* r) { w.engine.Spin("TOP"); return w.engine.ReportResult(r, ""); };
    CHECK(!play("win").tokenEarned);
    CHECK(!play("win").tokenEarned);
    CHECK(play("win").tokenEarned);
    CHECK(w.state.progress.tokens == 1 && w.state.progress.winStreak == 3);
    play("win"); play("win");
    CHECK(w.state.progress.winStreak % kWinsPerToken == 2);
    auto loss = play("loss");
    CHECK(loss.blacklisted);
    CHECK(w.state.progress.winStreak == 0);
    CHECK(w.state.progress.tokens == 1); // tokens survive a loss
    CHECK(w.state.IsBlacklisted(loss.championId));
    CHECK(w.state.history.back().result == "loss");
    CHECK(ErrorCode([&] { w.engine.ReportResult("loss", ""); }) == "NO_ACTIVE_MATCH");
    w.engine.Spin("TOP");
    CHECK(ErrorCode([&] { w.engine.ReportResult("draw", ""); }) == "INVALID_RESULT");

    // resurrection
    CHECK(ErrorCode([&] { w.engine.Resurrect("NotAChamp"); }) == "NOT_BLACKLISTED");
    w.engine.Resurrect(loss.championId);
    CHECK(!w.state.IsBlacklisted(loss.championId));
    CHECK(w.state.progress.tokens == 0 && w.state.progress.tokensSpent == 1);
    w.state.blacklist.push_back({"Garen", "Garen", "", ""});
    CHECK(ErrorCode([&] { w.engine.Resurrect("Garen"); }) == "NO_TOKENS");
    CHECK(w.state.IsBlacklisted("Garen"));
}

static void TestAutofill() {
    World w;
    w.engine.UpdateSettings(Json{{"autofillEnabled", true}, {"mainLane", "MID"}, {"autofillLane", "SUPPORT"}});
    const Match& m = w.engine.Spin("TOP"); // lane argument is ignored with autofill protection on
    CHECK(m.autofill && m.off);
    CHECK(m.main.lane == Lane::Mid && m.off->lane == Lane::Support);
    CHECK(m.main.championId != m.off->championId);
    const std::string mainId = m.main.championId;
    std::set<std::string> offs;
    for (int i = 0; i < kMaxChampionRerolls; ++i) {
        std::string before = w.state.PendingMatch()->off->championId;
        const Match& r = w.engine.RerollAutofill();
        CHECK(r.main.championId == mainId);
        CHECK(r.off->championId != before);
        CHECK(r.off->championId != mainId);
        offs.insert(r.off->championId);
    }
    CHECK(offs.size() == static_cast<size_t>(kMaxChampionRerolls));
    CHECK(ErrorCode([&] { w.engine.ReportResult("loss", ""); }) == "PLAYED_REQUIRED");
    const std::string offId = w.state.PendingMatch()->off->championId;
    auto o = w.engine.ReportResult("loss", "autofill");
    CHECK(o.championId == offId);
    CHECK(w.state.IsBlacklisted(offId));
    CHECK(!w.state.IsBlacklisted(mainId)); // never both
    CHECK(w.state.history.back().played == "autofill");
    CHECK(ErrorCode([&] { w.engine.UpdateSettings(Json{{"autofillLane", "MID"}}); }) == "INVALID_ARGUMENT");
    CHECK(ErrorCode([&] { w.engine.RerollAutofill(); }) == "NO_ACTIVE_MATCH");
    w.engine.UpdateSettings(Json{{"autofillEnabled", false}});
    w.engine.Spin("ADC");
    CHECK(ErrorCode([&] { w.engine.RerollAutofill(); }) == "NOT_AUTOFILL");
    CHECK(ErrorCode([&] { w.engine.ReportResult("win", "autofill"); }) == "NOT_AUTOFILL");
}

static void TestItems() {
    World w;
    for (int i = 0; i < 100; ++i) {
        const Match& m = w.engine.Spin(i % 2 ? "SUPPORT" : "ADC");
        const auto& items = m.main.items;
        CHECK(items.size() == 6);
        CHECK(std::set<std::string>(items.begin(), items.end()).size() == 6);
        std::set<std::string> names;
        for (auto& id : items) names.insert(w.items.Find(id)->name);
        CHECK(names.size() == 6);
        if (m.main.championId != "Cassiopeia") CHECK(w.items.Find(items[0])->category == ItemCategory::Boots);
        if (m.main.lane == Lane::Support) CHECK(w.items.Find(items[1])->category == ItemCategory::Support);
        // reroll slot keeps its category and stays unique
        for (int s = 0; s < 6; ++s) {
            const ItemCategory cat = w.items.Find(w.state.PendingMatch()->main.items[s])->category;
            const std::string before = w.state.PendingMatch()->main.items[s];
            const Match& r = w.engine.RerollItemSlot("main", s);
            CHECK(r.main.items[s] != before);
            CHECK(w.items.Find(r.main.items[s])->category == cat);
            CHECK(std::set<std::string>(r.main.items.begin(), r.main.items.end()).size() == 6);
        }
        CHECK(ErrorCode([&] { w.engine.RerollItemSlot("main", 6); }) == "INVALID_ARGUMENT");
        w.engine.ReportResult("win", "");
    }
    // Cassiopeia never gets boots
    w.state.blacklist.clear();
    for (auto* c : w.engine.AvailableFor(Lane::Mid))
        if (c->id != "Cassiopeia") w.state.blacklist.push_back({c->id, c->name, "", ""});
    const Match& cass = w.engine.Spin("MID");
    CHECK(cass.main.items.size() == 6);
    for (auto& id : cass.main.items) CHECK(w.items.Find(id)->category != ItemCategory::Boots);
    w.engine.ReportResult("win", "");
    // random items off => empty builds; turning it on fills the active match
    w.state.blacklist.clear();
    w.engine.UpdateSettings(Json{{"randomItems", false}});
    CHECK(w.engine.Spin("TOP").main.items.empty());
    w.engine.UpdateSettings(Json{{"randomItems", true}});
    CHECK(w.state.PendingMatch()->main.items.size() == 6);
    // ARAM never offers SR-only items
    w.engine.UpdateSettings(Json{{"gameMode", "ARAM"}});
    for (auto& id : w.state.PendingMatch()->main.items) CHECK(w.items.Find(id)->aram);
}

static void TestRankAndSettings() {
    World w;
    w.engine.SetRank("EMERALD", "II", 54);
    CHECK(w.state.rank.tier == "EMERALD" && w.state.rank.division == "II" && w.state.rank.lp == 54);
    w.engine.SetRank("MASTER", "II", 432);
    CHECK(w.state.rank.division.empty() && w.state.rank.lp == 432);
    CHECK(ErrorCode([&] { w.engine.SetRank("WOOD", "I", 0); }) == "INVALID_ARGUMENT");
    CHECK(ErrorCode([&] { w.engine.SetRank("GOLD", "V", 0); }) == "INVALID_ARGUMENT");
    CHECK(ErrorCode([&] { w.engine.SetRank("GOLD", "I", 101); }) == "INVALID_ARGUMENT");
    CHECK(ErrorCode([&] { w.engine.SetRank("GOLD", "I", -1); }) == "INVALID_ARGUMENT");
    CHECK(ErrorCode([&] { w.engine.UpdateSettings(Json{{"sound", "yes"}}); }) == "INVALID_ARGUMENT");
    CHECK(ErrorCode([&] { w.engine.UpdateSettings(Json{{"hacks", true}}); }) == "INVALID_ARGUMENT");
    w.engine.UpdateSettings(Json{{"volume", 7}});
    CHECK(w.state.settings.volume == 1.0);
}

static void TestPersistence() {
    fs::path dir = fs::temp_directory_path() / "lolroulette-test-save";
    fs::remove_all(dir);
    {
        World w;
        SaveStore store(dir);
        LoadReport rep;
        w.state = store.Load(rep);
        CHECK(rep.firstRun);
        w.engine.Spin("JUNGLE");
        w.engine.ReportResult("loss", "");
        w.engine.Spin("MID");
        w.engine.SetRank("DIAMOND", "I", 77);
        w.state.progress.tokens = 4;
        CHECK(store.Save(w.state));
        CHECK(store.Save(w.state)); // creates .bak
    }
    {
        SaveStore store(dir);
        LoadReport rep;
        AppState s = store.Load(rep);
        CHECK(!rep.firstRun && rep.warnings.empty());
        CHECK(s.history.size() == 2 && s.blacklist.size() == 1);
        CHECK(s.PendingMatch() && s.PendingMatch()->main.lane == Lane::Mid);
        CHECK(s.rank.tier == "DIAMOND" && s.rank.lp == 77 && s.progress.tokens == 4);
        CHECK(ToJson(s) == ToJson(AppStateFromJson(ToJson(s))));
    }
    {
        // corrupt the main save: it must be quarantined and the backup used
        std::ofstream(dir / "save.json", std::ios::trunc) << "{ this is not json";
        SaveStore store(dir);
        LoadReport rep;
        AppState s = store.Load(rep);
        CHECK(rep.recoveredFromBackup);
        CHECK(!rep.quarantinedFile.empty() && fs::exists(dir / rep.quarantinedFile));
        CHECK(s.blacklist.size() == 1 && s.progress.tokens == 4);
    }
    {
        // hostile/invalid values are repaired, not trusted
        Json j = {{"progress", {{"tokens", -5}, {"winStreak", "lots"}}},
                  {"rank", {{"tier", "GOLD"}, {"division", "IX"}, {"lp", 5000}}},
                  {"settings", {{"mainLane", "MID"}, {"autofillLane", "MID"}}},
                  {"blacklist", Json::array({{{"championId", "Zed"}}, {{"championId", "Zed"}}, {{"nope", 1}}})},
                  {"history", Json::array({{{"id", "a"}, {"main", {{"championId", "Zed"}, {"lane", "MID"}}}, {"result", "pending"}},
                                           {{"id", "b"}, {"main", {{"championId", "Ahri"}, {"lane", "MID"}}}, {"result", "pending"}},
                                           {{"id", "c"}, {"main", {{"championId", "Ahri"}, {"lane", "SPACE"}}}}})}};
        std::vector<std::string> warnings;
        AppState s = AppStateFromJson(j, &warnings);
        CHECK(s.progress.tokens == 0 && s.progress.winStreak == 0);
        CHECK(s.rank.division == "IV" && s.rank.lp == 100);
        CHECK(s.settings.autofillLane != s.settings.mainLane);
        CHECK(s.blacklist.size() == 1);
        CHECK(s.history.size() == 1 && s.history[0].id == "b");
        CHECK(!warnings.empty());
    }
    fs::remove_all(dir);
}

class FakeHttp : public IHttpClient {
public:
    bool online = true;
    std::map<std::string, std::string> files;
    bool Get(const std::string& url, std::string& body, std::string& error) override {
        if (!online) { error = "no connection"; return false; }
        auto it = files.find(url);
        if (it == files.end()) { error = "404"; return false; }
        body = it->second;
        return true;
    }
};

static void TestDataDragon() {
    fs::path dir = fs::temp_directory_path() / "lolroulette-test-cache";
    fs::remove_all(dir);
    FakeHttp http;
    std::string champ, item;
    ReadTextFile(g_fixtures / "champion.json", champ);
    ReadTextFile(g_fixtures / "item.json", item);
    http.files["https://ddragon.leagueoflegends.com/api/versions.json"] = R"(["16.23.1","16.22.1"])";
    http.files["https://ddragon.leagueoflegends.com/cdn/16.23.1/data/en_US/champion.json"] = champ;
    http.files["https://ddragon.leagueoflegends.com/cdn/16.23.1/data/en_US/item.json"] = item;

    DataDragonService svc(dir, &http);
    http.online = false;
    auto none = svc.Load();
    CHECK(!none.ok && none.offline && !none.error.empty());

    http.online = true;
    auto first = svc.Load();
    CHECK(first.ok && first.source == "online" && first.version == "16.23.1");
    CHECK(first.champions && first.champions->Size() == 173);
    CHECK(fs::exists(dir / "champion.json") && fs::exists(dir / "meta.json"));

    http.online = false;
    auto offline = svc.Load();
    CHECK(offline.ok && offline.source == "cache" && offline.offline && offline.version == "16.23.1");

    // new patch whose download is broken => keep using cache
    http.online = true;
    http.files["https://ddragon.leagueoflegends.com/api/versions.json"] = R"(["16.24.1"])";
    http.files["https://ddragon.leagueoflegends.com/cdn/16.24.1/data/en_US/champion.json"] = "{garbage";
    http.files["https://ddragon.leagueoflegends.com/cdn/16.24.1/data/en_US/item.json"] = item;
    auto broken = svc.Load();
    CHECK(broken.ok && broken.source == "cache" && broken.version == "16.23.1" && !broken.warnings.empty());

    CHECK(DataDragonService::IsValidVersion("16.23.1"));
    CHECK(!DataDragonService::IsValidVersion("../../etc"));
    fs::remove_all(dir);
}

static void TestRouter() {
    World w;
    auto c = std::make_shared<ChampionDatabase>(w.champs);
    auto i = std::make_shared<ItemDatabase>(w.items);
    int saves = 0;
    CommandRouter router(w.engine, [&](std::string&) { ++saves; return true; });
    router.SetData(c, i);
    router.Status().phase = "ready";
    router.RegisterHostCommand("ping", [](const Json&) { return Json{{"pong", true}}; });

    auto call = [&](const std::string& raw) { return router.HandleRaw(raw); };
    CHECK(call("not json")["error"]["code"] == "BAD_REQUEST");
    CHECK(call(R"({"id":1})")["error"]["code"] == "BAD_REQUEST");
    CHECK(call(R"({"id":1,"cmd":"format c:"})")["error"]["code"] == "UNKNOWN_COMMAND");
    CHECK(call(R"({"id":1,"cmd":"spin","args":[1,2]})")["error"]["code"] == "BAD_REQUEST");
    CHECK(call(R"({"id":2,"cmd":"ping"})")["data"]["pong"] == true);
    Json r = call(R"({"id":3,"cmd":"spin","args":{"lane":"JUNGLE"}})");
    CHECK(r["ok"] == true && r["id"] == 3);
    CHECK(r["data"]["match"]["main"]["lane"] == "JUNGLE");
    CHECK(r["data"]["match"]["main"]["items"].size() == 6);
    CHECK(r["data"]["state"]["pendingMatchId"].is_string());
    CHECK(call(R"({"id":4,"cmd":"spin"})")["error"]["code"] == "RESULT_REQUIRED");
    CHECK(call(R"({"id":5,"cmd":"rerollItem","args":{"which":"main","slot":"2"}})")["error"]["code"] == "INVALID_ARGUMENT");
    CHECK(call(R"({"id":6,"cmd":"reportResult","args":{"result":"win"}})")["ok"] == true);
    Json st = call(R"({"id":7,"cmd":"getState"})")["data"]["state"];
    CHECK(st["progress"]["winStreak"] == 1 && st["progress"]["streakProgress"] == 1);
    CHECK(st["history"].size() == 1 && st["history"][0]["result"] == "win");
    CHECK(call(R"({"id":8,"cmd":"getCatalog"})")["data"]["champions"].size() == 173);
    CHECK(call(R"({"id":9,"cmd":"setRank","args":{"tier":"GOLD","division":"II","lp":120}})")["ok"] == false);
    CHECK(call(R"({"id":10,"cmd":"reset","args":{"target":"all"}})")["ok"] == true);
    CHECK(w.state.history.empty());
    CHECK(saves == 3);
    CHECK(router.HandleRaw(std::string(70000, ' '))["error"]["code"] == "BAD_REQUEST");
}

static void TestSmartRng() {
    // weights
    {
        World w;
        CHECK(w.state.settings.smartRng);
        CHECK(w.engine.ChampionWeight(0) == 0.0);                      // no back-to-back repeat
        CHECK(w.engine.ChampionWeight(1) < w.engine.ChampionWeight(5)); // cooldown recovers
        CHECK(w.engine.ChampionWeight(5) < w.engine.ChampionWeight(9));
        CHECK(w.engine.ChampionWeight(10) == 1.0);                     // back to normal after the window
        CHECK(w.engine.ChampionWeight(-1) > 1.0);                       // never rolled => boosted
        CHECK(w.engine.ChampionWeight(80) > 1.0);                       // long unseen => boosted
        w.engine.UpdateSettings(Json{{"rngStrength", "STRONG"}});
        const double strong = w.engine.ChampionWeight(1);
        w.engine.UpdateSettings(Json{{"rngStrength", "LIGHT"}});
        CHECK(w.engine.ChampionWeight(1) > strong);
        CHECK(ErrorCode([&] { w.engine.UpdateSettings(Json{{"rngStrength", "MAX"}}); }) == "INVALID_ARGUMENT");
        CHECK(ErrorCode([&] { w.engine.UpdateSettings(Json{{"smartRng", 1}}); }) == "INVALID_ARGUMENT");
        w.engine.UpdateSettings(Json{{"smartRng", false}});
        CHECK(w.engine.ChampionWeight(0) == 1.0 && w.engine.ChampionWeight(-1) == 1.0);
    }
    // odds are a probability distribution; pure mode is uniform
    {
        World w;
        for (const std::string choice : {"RANDOM", "TOP", "SUPPORT"}) {
            double sum = 0;
            for (auto& o : w.engine.OddsForChoice(choice)) sum += o.chance;
            CHECK(std::abs(sum - 1.0) < 1e-9);
        }
        w.engine.UpdateSettings(Json{{"smartRng", false}});
        w.engine.Spin("MID"); w.engine.ReportResult("win", "");
        auto odds = w.engine.Odds(Lane::Mid);
        CHECK(std::abs(odds.front().chance - odds.back().chance) < 1e-12);
        CHECK(ErrorCode([&] { w.engine.OddsForChoice("BOT"); }) == "INVALID_ARGUMENT");
    }
    // smart mode in action: never repeats, recent champions are rarer, rolls carry their chance
    {
        World w;
        std::string prev;
        int repeats = 0;
        std::map<std::string, int> lastIndex;
        int closeRepeats = 0;
        for (int i = 0; i < 400; ++i) {
            const Match& m = w.engine.Spin("ADC");
            CHECK(m.main.chance > 0.0 && m.main.chance <= 1.0);
            if (m.main.championId == prev) ++repeats;
            auto it = lastIndex.find(m.main.championId);
            if (it != lastIndex.end() && i - it->second <= 3) ++closeRepeats;
            lastIndex[m.main.championId] = i;
            prev = m.main.championId;
            w.engine.ReportResult("win", "");
        }
        CHECK(repeats == 0);
        // 29 ADCs: pure random would repeat within 3 rolls ~10% of the time; smart RNG far less
        CHECK(closeRepeats < 15);
        auto odds = w.engine.Odds(Lane::Adc);
        const auto& last = w.state.history.back().main.championId;
        for (auto& o : odds) if (o.champion->id == last) CHECK(o.chance == 0.0);
        CHECK(odds.front().lastSeen != 0);
    }
    // a lone available champion is still rollable even right after being rolled
    {
        World w;
        for (auto* c : w.engine.AvailableFor(Lane::Mid))
            if (c->id != "Ahri") w.state.blacklist.push_back({c->id, c->name, "", ""});
        w.engine.Spin("MID"); w.engine.ReportResult("win", "");
        CHECK(w.engine.Spin("MID").main.championId == "Ahri");
        CHECK(w.state.PendingMatch()->main.chance == 1.0);
    }
    // random lane: the lane you just had is less likely
    {
        World w;
        w.engine.Spin("JUNGLE"); w.engine.ReportResult("win", "");
        double jungle = 0, top = 0, sum = 0;
        for (auto& [l, c] : w.engine.LaneOdds()) { sum += c; if (l == Lane::Jungle) jungle = c; if (l == Lane::Top) top = c; }
        CHECK(jungle < top && std::abs(sum - 1.0) < 1e-9);
    }
    // chance survives save/load; router exposes odds
    {
        World w;
        w.engine.Spin("TOP");
        AppState copy = AppStateFromJson(ToJson(w.state));
        CHECK(copy.history.back().main.chance == w.state.history.back().main.chance);
        CHECK(copy.settings.smartRng && copy.settings.rngStrength == "NORMAL");
        CommandRouter router(w.engine, [](std::string&) { return true; });
        Json r = router.HandleRaw(R"({"id":1,"cmd":"getOdds","args":{"lane":"RANDOM"}})");
        CHECK(r["ok"] == true && r["data"]["lanes"].size() == 5 && r["data"]["champions"].size() == 173);
        CHECK(router.HandleRaw(R"({"id":2,"cmd":"getOdds","args":{"lane":"SPACE"}})")["error"]["code"] == "INVALID_ARGUMENT");
    }
}

static void TestRerollsBlacklistToggleLanguage() {
    // champion rerolls: 3 per match, shared between main and autofill
    {
        World w;
        const std::string first = w.engine.Spin("TOP").main.championId;
        CHECK(ErrorCode([&] { w.engine.RerollChampion("autofill"); }) == "NOT_AUTOFILL");
        std::string prev = first;
        for (int i = 0; i < kMaxChampionRerolls; ++i) {
            const Match& m = w.engine.RerollChampion("main");
            CHECK(m.main.championId != prev);
            CHECK(m.main.lane == Lane::Top && m.main.items.size() == 6 && m.main.chance > 0);
            CHECK(m.rerolls == i + 1);
            prev = m.main.championId;
        }
        CHECK(ErrorCode([&] { w.engine.RerollChampion("main"); }) == "NO_REROLLS");
        CHECK(w.state.PendingMatch()->main.championId == prev);
        CHECK(AppStateFromJson(ToJson(w.state)).history.back().rerolls == 3);
        w.engine.ReportResult("win", "");
        CHECK(ErrorCode([&] { w.engine.RerollChampion("main"); }) == "NO_ACTIVE_MATCH");
        CHECK(w.engine.Spin("TOP").rerolls == 0); // fresh budget every match
    }
    {
        World w;
        w.engine.UpdateSettings(Json{{"autofillEnabled", true}, {"mainLane", "MID"}, {"autofillLane", "SUPPORT"}});
        w.engine.Spin("RANDOM");
        const std::string off = w.state.PendingMatch()->off->championId;
        const Match& a = w.engine.RerollChampion("main");
        CHECK(a.off->championId == off && a.main.championId != off && a.main.lane == Lane::Mid);
        w.engine.RerollAutofill();
        const Match& b = w.engine.RerollChampion("autofill");
        CHECK(b.rerolls == 3 && b.off->lane == Lane::Support && b.off->championId != b.main.championId);
        CHECK(ErrorCode([&] { w.engine.RerollAutofill(); }) == "NO_REROLLS");
        CHECK(ErrorCode([&] { w.engine.RerollChampion("both"); }) == "INVALID_ARGUMENT");
    }
    // blacklist system can be switched off
    {
        World w;
        w.engine.Spin("MID");
        auto o = w.engine.ReportResult("loss", "");
        CHECK(o.blacklisted && w.state.IsBanned(o.championId));
        const size_t before = w.engine.AvailableFor(Lane::Mid).size();
        w.engine.UpdateSettings(Json{{"blacklistEnabled", false}});
        CHECK(!w.state.IsBanned(o.championId) && w.state.IsBlacklisted(o.championId)); // kept, just inactive
        CHECK(w.engine.AvailableFor(Lane::Mid).size() == before + 1);
        w.engine.Spin("ADC");
        auto o2 = w.engine.ReportResult("loss", "");
        CHECK(!o2.blacklisted && !w.state.IsBlacklisted(o2.championId));
        CHECK(w.state.progress.winStreak == 0 && w.state.blacklist.size() == 1);
        CHECK(ErrorCode([&] { w.engine.UpdateSettings(Json{{"blacklistEnabled", "no"}}); }) == "INVALID_ARGUMENT");
        w.engine.UpdateSettings(Json{{"blacklistEnabled", true}});
        CHECK(w.state.IsBanned(o.championId));
        CHECK(!AppStateFromJson(Json{{"settings", {{"blacklistEnabled", false}}}}).settings.blacklistEnabled);
    }
    // language
    {
        World w;
        CHECK(w.state.settings.language == "en" && DataDragonLocale("de") == "de_DE" && DataDragonLocale("tr") == "tr_TR");
        w.engine.UpdateSettings(Json{{"language", "tr"}});
        CHECK(ErrorCode([&] { w.engine.UpdateSettings(Json{{"language", "fr"}}); }) == "INVALID_ARGUMENT");
        w.engine.Reset("all");
        CHECK(w.state.settings.language == "tr"); // reset keeps the UI language
        CHECK(AppStateFromJson(Json{{"settings", {{"language", "xx"}}}}).settings.language == "en");
        int hooks = 0;
        CommandRouter router(w.engine, [](std::string&) { return true; });
        router.SetSettingsHook([&](const Settings& a, const Settings& b) { if (a.language != b.language) ++hooks; });
        router.HandleRaw(R"({"id":1,"cmd":"updateSettings","args":{"patch":{"language":"de"}}})");
        router.HandleRaw(R"({"id":2,"cmd":"updateSettings","args":{"patch":{"sound":false}}})");
        CHECK(hooks == 1);
        Json st = router.HandleRaw(R"({"id":3,"cmd":"getState"})")["data"]["state"];
        CHECK(st["settings"]["language"] == "de" && st["settings"]["blacklistEnabled"] == true);
    }
}

static void TestLaneReroll() {
    {
        World w;
        w.engine.Spin("TOP");
        const Match& m = w.engine.RerollChampion("main", "SUPPORT");
        CHECK(m.main.lane == Lane::Support && MaskHas(w.champs.Find(m.main.championId)->lanes, Lane::Support));
        CHECK(m.main.items.size() == 6 && w.items.Find(m.main.items[1])->category == ItemCategory::Support);
        CHECK(m.rerolls == 1 && m.main.chance > 0);
        CHECK(ErrorCode([&] { w.engine.RerollChampion("main", "BOT"); }) == "INVALID_ARGUMENT");
        w.engine.RerollChampion("main", "JUNGLE");
        w.engine.RerollChampion("main", "");          // same lane
        CHECK(w.state.PendingMatch()->main.lane == Lane::Jungle);
        CHECK(ErrorCode([&] { w.engine.RerollChampion("main", "ADC"); }) == "NO_REROLLS"); // shares the 3-reroll budget
        w.engine.ReportResult("win", "");
        CHECK(w.state.history.back().main.lane == Lane::Jungle); // history records the lane actually played
    }
    {
        World w;
        w.engine.UpdateSettings(Json{{"autofillEnabled", true}, {"mainLane", "MID"}, {"autofillLane", "SUPPORT"}});
        w.engine.Spin("RANDOM");
        CHECK(ErrorCode([&] { w.engine.RerollChampion("autofill", "MID"); }) == "LANE_TAKEN");
        CHECK(ErrorCode([&] { w.engine.RerollChampion("main", "SUPPORT"); }) == "LANE_TAKEN");
        CHECK(w.state.PendingMatch()->rerolls == 0); // a refused lane change costs nothing
        const std::string mainId = w.state.PendingMatch()->main.championId;
        const Match& m = w.engine.RerollChampion("autofill", "ADC");
        CHECK(m.off->lane == Lane::Adc && m.main.championId == mainId && m.main.lane == Lane::Mid);
        CommandRouter router(w.engine, [](std::string&) { return true; });
        Json r = router.HandleRaw(R"({"id":1,"cmd":"rerollChampion","args":{"which":"main","lane":"TOP"}})");
        CHECK(r["ok"] == true && r["data"]["state"]["lastMatch"]["main"]["lane"] == "TOP");
        CHECK(router.HandleRaw(R"({"id":2,"cmd":"rerollChampion","args":{"which":"main","lane":"ADC"}})")["error"]["code"] == "LANE_TAKEN");
    }
}

static Json Eog(int64_t gameId, const std::string& key, bool win, int64_t length = 1800, bool early = false, const char* gameType = "MATCHED_GAME") {
    return Json{{"gameId", gameId}, {"gameLength", length}, {"gameMode", "CLASSIC"}, {"gameType", gameType}, {"queueType", "RANKED_SOLO_5x5"},
                {"gameEndedInEarlySurrender", early},
                {"localPlayer", {{"championId", std::stoll(key)}, {"championName", "x"}, {"stats", {{win ? "WIN" : "LOSE", 1}}}}},
                {"teams", Json::array({{{"isPlayerTeam", true}, {"isWinningTeam", win}}, {{"isPlayerTeam", false}, {"isWinningTeam", !win}}})}};
}

static void TestLiveTracking() {
    // parsers
    {
        auto g = ParseEndOfGame(Eog(42, "103", true));
        CHECK(g && g->gameId == 42 && g->championKey == "103" && g->win && !g->remake && g->countable);
        Json noTeams = Eog(43, "7", false); noTeams.erase("teams");
        auto g2 = ParseEndOfGame(noTeams);
        CHECK(g2 && !g2->win); // falls back to the LOSE stat
        CHECK(ParseEndOfGame(Eog(44, "7", true, 180))->remake);
        CHECK(ParseEndOfGame(Eog(45, "7", true, 900, true))->remake);
        CHECK(!ParseEndOfGame(Eog(46, "7", true, 1800, false, "CUSTOM_GAME"))->countable);
        CHECK(!ParseEndOfGame(Json::object()) && !ParseEndOfGame(Json{{"localPlayer", {{"championId", 0}}}}));

        Json hist = {{"games", {{"games", Json::array({
            {{"gameId", 1}, {"gameCreation", 1000}, {"gameDuration", 1500}, {"queueId", 420}, {"gameType", "MATCHED_GAME"}, {"gameMode", "CLASSIC"},
             {"participants", Json::array({{{"championId", 22}, {"stats", {{"win", false}}}}})}},
            {{"gameId", 2}, {"gameCreation", 5000000}, {"gameDuration", 1600}, {"queueId", 420}, {"gameType", "MATCHED_GAME"}, {"gameMode", "CLASSIC"},
             {"participants", Json::array({{{"championId", 103}, {"stats", {{"win", true}}}}})}}})}}}};
        auto h = ParseLatestMatch(hist);
        CHECK(h && h->gameId == 2 && h->championKey == "103" && h->win && h->endedAtMs == 5000000 + 1600 * 1000);

        Json ranked = {{"queues", Json::array({{{"queueType", "RANKED_SOLO_5x5"}, {"tier", "GOLD"}, {"division", "II"}, {"leaguePoints", 54}},
                                               {{"queueType", "RANKED_FLEX_SR"}, {"tier", "MASTER"}, {"division", "NA"}, {"leaguePoints", 230}}})}};
        auto solo = ParseRankedStats(ranked, "SOLO");
        CHECK(solo && solo->tier == "GOLD" && solo->division == "II" && solo->lp == 54);
        auto flex = ParseRankedStats(ranked, "FLEX");
        CHECK(flex && flex->tier == "MASTER" && flex->division.empty() && flex->lp == 230);
        CHECK(!ParseRankedStats(Json{{"queues", Json::array({{{"queueType", "RANKED_SOLO_5x5"}, {"tier", "NONE"}, {"division", "NA"}}})}}, "SOLO"));
        CHECK(IsoUtcToUnixMs("1970-01-01T00:00:10Z") == 10000 && IsoUtcToUnixMs("2026-11-27T00:00:00Z") == 1795737600000LL);
    }
    // auto-registration
    {
        World w;
        const Match& m = w.engine.Spin("MID");
        const std::string key = w.champs.Find(m.main.championId)->key;
        const std::string otherKey = w.champs.Find(m.main.championId == "Ahri" ? "Zed" : "Ahri")->key;
        CHECK(w.engine.ApplyFinishedGame(*ParseEndOfGame(Eog(100, otherKey, true))).status == "champion_mismatch");
        CHECK(w.state.PendingMatch() != nullptr); // nothing registered for a different champion
        CHECK(w.engine.ApplyFinishedGame(*ParseEndOfGame(Eog(101, key, false, 150))).status == "remake");
        CHECK(w.engine.ApplyFinishedGame(*ParseEndOfGame(Eog(102, key, false, 1800, false, "CUSTOM_GAME"))).status == "ignored_queue");
        auto o = w.engine.ApplyFinishedGame(*ParseEndOfGame(Eog(103, key, false)));
        CHECK(o.status == "registered" && o.result.result == "loss" && o.result.blacklisted);
        CHECK(w.state.history.back().result == "loss" && w.state.progress.winStreak == 0);
        CHECK(w.engine.ApplyFinishedGame(*ParseEndOfGame(Eog(103, key, false))).status == "duplicate");
        CHECK(w.engine.ApplyFinishedGame(*ParseEndOfGame(Eog(104, key, true))).status == "no_match");

        // autofill: the champion decides which card was played
        w.engine.UpdateSettings(Json{{"autofillEnabled", true}, {"mainLane", "TOP"}, {"autofillLane", "SUPPORT"}});
        const Match& af = w.engine.Spin("RANDOM");
        const std::string offKey = w.champs.Find(af.off->championId)->key;
        auto o2 = w.engine.ApplyFinishedGame(*ParseEndOfGame(Eog(105, offKey, true)));
        CHECK(o2.status == "registered" && o2.result.result == "win" && w.state.history.back().played == "autofill");
        CHECK(w.state.progress.winStreak == 1);

        // games that ended before the champion was rolled are never applied
        w.engine.Spin("TOP");
        FinishedGame old;
        old.gameId = 106; old.championKey = w.champs.Find(w.state.PendingMatch()->main.championId)->key; old.win = true;
        old.endedAtMs = IsoUtcToUnixMs(w.state.PendingMatch()->createdAt) - 60000;
        CHECK(w.engine.ApplyFinishedGame(old).status == "too_old");
        w.engine.UpdateSettings(Json{{"liveTracking", false}});
        old.gameId = 107; old.endedAtMs = 0;
        CHECK(w.engine.ApplyFinishedGame(old).status == "disabled" && w.state.PendingMatch());
        CHECK(AppStateFromJson(ToJson(w.state)).trackedGameIds.size() == w.state.trackedGameIds.size());
    }
    // rank sync + router events
    {
        World w;
        CommandRouter router(w.engine, [](std::string&) { return true; });
        auto c = std::make_shared<ChampionDatabase>(w.champs);
        auto i = std::make_shared<ItemDatabase>(w.items);
        router.SetData(c, i);
        Json ranked = {{"queues", Json::array({{{"queueType", "RANKED_SOLO_5x5"}, {"tier", "PLATINUM"}, {"division", "III"}, {"leaguePoints", 12}}})}};
        Json ev = router.HandleLiveEvent("ranked", ranked);
        CHECK(ev.size() == 2 && ev[0]["name"] == "rankSynced" && w.state.rank.tier == "PLATINUM" && w.state.rank.lp == 12);
        CHECK(router.HandleLiveEvent("ranked", ranked).empty()); // unchanged => no event
        w.engine.UpdateSettings(Json{{"rankQueue", "FLEX"}});
        CHECK(router.HandleLiveEvent("ranked", ranked).empty() && w.state.rank.tier == "PLATINUM"); // unranked in flex: keep
        w.engine.UpdateSettings(Json{{"liveRankSync", false}, {"rankQueue", "SOLO"}});
        ranked["queues"][0]["leaguePoints"] = 40;
        CHECK(router.HandleLiveEvent("ranked", ranked).empty() && w.state.rank.lp == 12);
        CHECK(ErrorCode([&] { w.engine.UpdateSettings(Json{{"rankQueue", "ARAM"}}); }) == "INVALID_ARGUMENT");

        CHECK(router.HandleLiveEvent("status", Json{{"connected", true}, {"phase", "ChampSelect"}}).size() == 1);
        CHECK(router.HandleLiveEvent("status", Json{{"connected", true}, {"phase", "ChampSelect"}}).empty());
        CHECK(router.StatePayload()["live"]["phase"] == "ChampSelect");

        const Match& m = w.engine.Spin("ADC");
        Json ev2 = router.HandleLiveEvent("eog", Eog(200, w.champs.Find(m.main.championId)->key, true));
        CHECK(ev2.size() == 2 && ev2[0]["name"] == "liveResult" && ev2[0]["data"]["status"] == "registered");
        CHECK(ev2[0]["data"]["outcome"]["result"] == "win" && ev2[1]["data"]["state"]["pendingMatchId"].is_null());
        CHECK(router.HandleLiveEvent("eog", Eog(200, "1", true)).empty()); // same game again
        CHECK(router.HandleLiveEvent("eog", Json{{"junk", 1}}).empty());
    }
}

int main(int argc, char** argv) {
    g_fixtures = argc > 1 ? fs::path(argv[1]) : fs::path("tests/fixtures");
    if (!fs::exists(g_fixtures / "champion.json")) g_fixtures = fs::path("../fixtures"); // VS working dir = project dir
    if (!fs::exists(g_fixtures / "champion.json")) g_fixtures = fs::path("../../tests/fixtures");
    if (!fs::exists(g_fixtures / "champion.json")) g_fixtures = fs::path("../../../tests/fixtures");
    const std::pair<const char*, void (*)()> tests[] = {
        {"lane table", TestLaneTable},         {"item classification", TestItemClassification},
        {"spin rules", TestSpinRules},         {"streak/tokens/blacklist", TestStreakTokensBlacklist},
        {"autofill", TestAutofill},            {"items", TestItems},
        {"rank & settings", TestRankAndSettings}, {"persistence", TestPersistence},
        {"data dragon cache", TestDataDragon}, {"command router", TestRouter},
        {"smart rng", TestSmartRng},           {"rerolls/blacklist toggle/language", TestRerollsBlacklistToggleLanguage},
        {"lane reroll", TestLaneReroll},       {"live tracking", TestLiveTracking},
    };
    for (auto& [name, fn] : tests) {
        const int before = g_failures;
        try { fn(); } catch (const std::exception& e) { ++g_failures; std::cerr << "  EXCEPTION " << e.what() << "\n"; }
        std::cout << (g_failures == before ? "[PASS] " : "[FAIL] ") << name << "\n";
    }
    std::cout << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
