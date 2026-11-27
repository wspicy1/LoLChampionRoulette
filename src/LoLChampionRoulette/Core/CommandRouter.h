// CommandRouter.h - the only entry point from the JavaScript UI into the C++ core.
//
// Every request is {"id": <number|string>, "cmd": "<name>", "args": {...}} and every reply is
// {"type":"response","id":..,"ok":true,"data":{..}} or {"ok":false,"error":{"code","message"}}.
// Requests are validated here and again by GameEngine; nothing the page sends is trusted.
#pragma once

#include "GameEngine.h"
#include "Json.h"

#include <functional>
#include <map>
#include <memory>
#include <string>

namespace lol {

struct DataStatus {
    std::string phase = "loading"; // loading | ready | error
    std::string version;
    std::string source;            // online | cache
    std::string locale;            // Data Dragon locale of the loaded data, e.g. de_DE
    bool offline = false;
    std::string error;
    std::vector<std::string> warnings;
};

struct LiveStatus {
    bool connected = false;  // League client found and answering
    std::string phase;       // gameflow phase, e.g. "ChampSelect", "InProgress"
};

class CommandRouter {
public:
    using SaveFn = std::function<bool(std::string& error)>;
    using HostFn = std::function<Json(const Json& args)>;
    using SettingsHook = std::function<void(const Settings& before, const Settings& after)>;

    CommandRouter(GameEngine& engine, SaveFn save);

    void SetData(std::shared_ptr<ChampionDatabase> champions, std::shared_ptr<ItemDatabase> items);
    DataStatus& Status() { return status_; }
    void SetStartupNotices(std::vector<std::string> notices) { notices_ = std::move(notices); }

    // Host-level commands (fullscreen, retry download, ...) supplied by the platform layer.
    void RegisterHostCommand(const std::string& name, HostFn fn) { host_[name] = std::move(fn); }
    // Called after settings changed (e.g. the host reloads Data Dragon when the language changes).
    void SetSettingsHook(SettingsHook hook) { settingsHook_ = std::move(hook); }

    // Parses and handles a raw message string from the page. Always returns a response object.
    Json HandleRaw(const std::string& message);
    Json Handle(const Json& request);

    // Feeds data read from the League client into the core. kind: "status" | "eog" | "history" | "ranked".
    // Returns the events to push to the page as [{"name":..,"data":..}].
    Json HandleLiveEvent(const std::string& kind, const Json& payload);
    LiveStatus& Live() { return live_; }

    Json StatePayload() const;  // full UI state
    Json CatalogPayload() const; // champion list for the UI

private:
    Json Dispatch(const std::string& cmd, const Json& args);
    Json MatchToJson(const Match& m) const;
    Json PickToJson(const Pick& p) const;
    void Persist();

    GameEngine& engine_;
    SaveFn save_;
    std::shared_ptr<ChampionDatabase> champions_;
    std::shared_ptr<ItemDatabase> items_;
    DataStatus status_;
    std::map<std::string, HostFn> host_;
    std::string lastSaveError_;
    std::vector<std::string> notices_;
    SettingsHook settingsHook_;
    LiveStatus live_;
};

} // namespace lol
