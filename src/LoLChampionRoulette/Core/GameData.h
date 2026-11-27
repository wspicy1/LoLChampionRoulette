// GameData.h - parsed Data Dragon champion and item databases.
#pragma once

#include "Json.h"
#include "Lanes.h"

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace lol {

enum class GameMode { SummonersRift, Aram };
std::string GameModeToCode(GameMode m);              // "SR" | "ARAM"
bool GameModeFromCode(const std::string& code, GameMode& out);
const char* GameModeMapId(GameMode m);               // Data Dragon map id: "11" | "12"

struct Champion {
    std::string id;       // Data Dragon id, e.g. "MonkeyKing"
    std::string key;      // numeric key as string, e.g. "62"
    std::string name;     // display name, e.g. "Wukong"
    std::string title;    // e.g. "the Monkey King"
    std::string imageFile;// square icon file name, e.g. "MonkeyKing.png"
    std::vector<std::string> tags;
    LaneMask lanes = 0;
    bool lanesFromTags = false;
};

class ChampionDatabase {
public:
    // Parses Data Dragon champion.json. Throws std::runtime_error on invalid data.
    void LoadFromDataDragon(const Json& championJson);
    // Optional user overrides: { "ChampionId": ["TOP","MID"], ... }
    void ApplyLaneOverrides(const Json& overrides);

    bool Empty() const { return champions_.empty(); }
    size_t Size() const { return champions_.size(); }
    const Champion* Find(const std::string& id) const;
    const Champion* FindByKey(const std::string& key) const; // numeric key, e.g. "103"
    const std::vector<Champion>& All() const { return champions_; }

private:
    std::vector<Champion> champions_;              // sorted by name
    std::unordered_map<std::string, size_t> index_; // id -> position
};

enum class ItemCategory { Legendary, Boots, Support };

struct Item {
    std::string id;
    std::string name;
    std::string plaintext;
    int goldTotal = 0;
    std::vector<std::string> tags;
    ItemCategory category = ItemCategory::Legendary;
    bool sr = false;   // valid on Summoner's Rift (map 11)
    bool aram = false; // valid on Howling Abyss (map 12)
};

class ItemDatabase {
public:
    // Parses Data Dragon item.json and classifies every completed item. Throws on invalid data.
    void LoadFromDataDragon(const Json& itemJson);

    bool Empty() const { return items_.empty(); }
    const Item* Find(const std::string& id) const;
    // Every item of a category that is valid in the given mode.
    std::vector<const Item*> Pool(ItemCategory cat, GameMode mode) const;
    size_t Count(ItemCategory cat, GameMode mode) const { return Pool(cat, mode).size(); }

private:
    std::map<std::string, Item> items_;
};

} // namespace lol
