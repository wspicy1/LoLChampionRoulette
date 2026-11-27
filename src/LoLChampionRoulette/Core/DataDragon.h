// DataDragon.h - downloads champion/item data from Riot Data Dragon and keeps an offline cache.
#pragma once

#include "GameData.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace lol {

constexpr const char* kDataDragonBase = "https://ddragon.leagueoflegends.com";

// Implemented by the platform layer (WinHTTP on Windows, a file reader in tests).
class IHttpClient {
public:
    virtual ~IHttpClient() = default;
    virtual bool Get(const std::string& url, std::string& body, std::string& error) = 0;
};

struct GameDataBundle {
    bool ok = false;
    std::string version;
    std::string locale;   // e.g. en_US
    std::string source;   // "online" (fresh download), "cache" (offline/fallback)
    bool offline = false; // network was unavailable
    std::string error;    // fatal error when !ok
    std::vector<std::string> warnings;
    std::shared_ptr<ChampionDatabase> champions;
    std::shared_ptr<ItemDatabase> items;
};

class DataDragonService {
public:
    DataDragonService(std::filesystem::path cacheDir, IHttpClient* http, std::string locale = "en_US");

    // Blocking. Safe to call from a worker thread (touches only its own files).
    GameDataBundle Load();

    static bool IsValidVersion(const std::string& v);

private:
    bool LoadFromCache(GameDataBundle& out, std::string& why);
    std::filesystem::path dir_;
    IHttpClient* http_;
    std::string locale_;
};

} // namespace lol
