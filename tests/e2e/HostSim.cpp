// HostSim.cpp - runs the real C++ core behind a line-based stdin/stdout channel so the web UI can be
// exercised end-to-end in a headless browser on any OS (see tests/e2e/run-e2e.mjs).
// Each stdin line is a request string exactly as the page posts it; each stdout line is a message
// exactly as AppWindow would post it back with PostWebMessageAsJson.
//
// usage: HostSim <fixtures-dir> <data-dir> [--offline]
#include "../../src/LoLChampionRoulette/Core/CommandRouter.h"
#include "../../src/LoLChampionRoulette/Core/DataDragon.h"
#include "../../src/LoLChampionRoulette/Core/SaveStore.h"

#include <iostream>

using namespace lol;
namespace fs = std::filesystem;

class FixtureHttp : public IHttpClient {
public:
    fs::path dir;
    bool online = true;
    bool Get(const std::string& url, std::string& body, std::string& error) override {
        if (!online) { error = "offline (simulated)"; return false; }
        if (url.find("/api/versions.json") != std::string::npos) { body = R"(["16.23.1"])"; return true; }
        const auto slash = url.rfind('/');
        return ReadTextFile(dir / url.substr(slash + 1), body) || (error = "404", false);
    }
};

int main(int argc, char** argv) {
    if (argc < 3) { std::cerr << "usage: HostSim <fixtures> <data-dir> [--offline]\n"; return 2; }
    std::ios::sync_with_stdio(false);
    FixtureHttp http;
    http.dir = argv[1];
    http.online = !(argc > 3 && std::string(argv[3]) == "--offline");
    const fs::path dataDir = argv[2];

    SaveStore store(dataDir / "data");
    LoadReport report;
    AppState state = store.Load(report);
    GameEngine engine(state);
    CommandRouter router(engine, [&](std::string& err) { return store.Save(state, &err); });
    bool fullscreen = false;

    auto emit = [](const Json& j) { std::cout << j.dump(-1, ' ', false, Json::error_handler_t::replace) << "\n" << std::flush; };
    auto load = [&]() {
        const std::string locale = DataDragonLocale(state.settings.language);
        DataDragonService svc(dataDir / "cache" / locale, &http, locale);
        GameDataBundle b = svc.Load();
        DataStatus& st = router.Status();
        st.warnings = b.warnings;
        if (b.ok) {
            router.SetData(b.champions, b.items);
            st.phase = "ready"; st.version = b.version; st.source = b.source; st.offline = b.offline; st.error.clear();
            st.locale = b.locale;
        } else if (!engine.DataReady()) {
            st.phase = "error"; st.error = b.error; st.offline = b.offline;
        }
    };
    bool reloadRequested = false;
    router.RegisterHostCommand("retryData", [&](const Json&) {
        http.online = true; // a retry in the simulator always "finds" the network
        reloadRequested = true;
        router.Status().phase = engine.DataReady() ? "ready" : "loading";
        return Json{{"state", router.StatePayload()}};
    });
    router.RegisterHostCommand("setFullscreen", [&](const Json& a) {
        fullscreen = a.contains("fullscreen") && a["fullscreen"].is_boolean() ? a["fullscreen"].get<bool>() : !fullscreen;
        return Json{{"fullscreen", fullscreen}};
    });
    // simulates data arriving from the League client: {"kind": "eog"|"history"|"ranked"|"status", "payload": {...}}
    std::vector<Json> pendingEvents;
    router.RegisterHostCommand("simLive", [&](const Json& a) {
        const Json ev = router.HandleLiveEvent(JStr(a, "kind"), a.contains("payload") ? a["payload"] : Json::object());
        for (const auto& e : ev) pendingEvents.push_back(e);
        return Json::object();
    });
    router.RegisterHostCommand("openDataFolder", [](const Json&) { return Json::object(); });
    router.RegisterHostCommand("getAppInfo", [&](const Json&) { return Json{{"appVersion", "1.0.0"}, {"fullscreen", fullscreen}}; });

    router.SetSettingsHook([&](const Settings& a, const Settings& b) { if (a.language != b.language) reloadRequested = true; });
    load();
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        emit(router.HandleRaw(line));
        for (const auto& e : pendingEvents) emit(Json{{"type", "event"}, {"name", e["name"]}, {"data", e["data"]}});
        pendingEvents.clear();
        if (reloadRequested) {
            reloadRequested = false;
            load();
            emit(Json{{"type", "event"}, {"name", "state"}, {"data", {{"state", router.StatePayload()}}}});
        }
    }
    return 0;
}
