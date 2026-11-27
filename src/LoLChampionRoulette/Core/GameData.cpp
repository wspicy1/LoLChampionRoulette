#include "GameData.h"

#include <algorithm>
#include <set>
#include <stdexcept>

namespace lol {

std::string GameModeToCode(GameMode m) { return m == GameMode::Aram ? "ARAM" : "SR"; }

bool GameModeFromCode(const std::string& code, GameMode& out) {
    if (code == "SR") { out = GameMode::SummonersRift; return true; }
    if (code == "ARAM") { out = GameMode::Aram; return true; }
    return false;
}

const char* GameModeMapId(GameMode m) { return m == GameMode::Aram ? "12" : "11"; }

namespace {
std::vector<std::string> StringArray(const Json& j, const char* key) {
    std::vector<std::string> out;
    if (!j.is_object()) return out;
    auto it = j.find(key);
    if (it == j.end() || !it->is_array()) return out;
    for (const auto& v : *it)
        if (v.is_string()) out.push_back(v.get<std::string>());
    return out;
}

bool Contains(const std::vector<std::string>& v, const char* s) {
    return std::find(v.begin(), v.end(), s) != v.end();
}

// Data Dragon ids only use these characters; anything else is rejected so the id is
// always safe to embed in a URL path or file name.
bool IsSafeId(const std::string& s) {
    if (s.empty() || s.size() > 64) return false;
    for (char c : s) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        if (!ok) return false;
    }
    return true;
}
} // namespace

// ---------------------------------------------------------------- champions

void ChampionDatabase::LoadFromDataDragon(const Json& championJson) {
    if (!championJson.is_object() || !championJson.contains("data") || !championJson["data"].is_object())
        throw std::runtime_error("champion.json has no 'data' object");

    std::vector<Champion> list;
    for (auto it = championJson["data"].begin(); it != championJson["data"].end(); ++it) {
        const Json& c = it.value();
        Champion ch;
        ch.id = JStr(c, "id", it.key());
        if (!IsSafeId(ch.id)) continue;
        ch.key = JStr(c, "key");
        ch.name = JStr(c, "name", ch.id);
        ch.title = JStr(c, "title");
        ch.tags = StringArray(c, "tags");
        ch.imageFile = c.contains("image") ? JStr(c["image"], "full", ch.id + ".png") : ch.id + ".png";
        // the image file name is used in a URL, so it must stay a plain "<id>.png"
        if (ch.imageFile.find('/') != std::string::npos || ch.imageFile.find('\\') != std::string::npos ||
            ch.imageFile.find("..") != std::string::npos)
            ch.imageFile = ch.id + ".png";
        ch.lanes = BuiltInLanesFor(ch.id);
        if (ch.lanes == 0) {
            ch.lanes = LanesFromTags(ch.tags);
            ch.lanesFromTags = true;
        }
        list.push_back(std::move(ch));
    }
    if (list.empty()) throw std::runtime_error("champion.json contains no champions");

    std::sort(list.begin(), list.end(), [](const Champion& a, const Champion& b) { return a.name < b.name; });
    champions_ = std::move(list);
    index_.clear();
    for (size_t i = 0; i < champions_.size(); ++i) index_[champions_[i].id] = i;
}

void ChampionDatabase::ApplyLaneOverrides(const Json& overrides) {
    if (!overrides.is_object()) return;
    for (auto it = overrides.begin(); it != overrides.end(); ++it) {
        auto pos = index_.find(it.key());
        if (pos == index_.end() || !it.value().is_array()) continue;
        std::vector<std::string> codes;
        for (const auto& v : it.value())
            if (v.is_string()) codes.push_back(v.get<std::string>());
        LaneMask m = ParseLaneList(codes);
        if (m != 0) {
            champions_[pos->second].lanes = m;
            champions_[pos->second].lanesFromTags = false;
        }
    }
}

const Champion* ChampionDatabase::FindByKey(const std::string& key) const {
    for (const auto& c : champions_)
        if (c.key == key) return &c;
    return nullptr;
}

const Champion* ChampionDatabase::Find(const std::string& id) const {
    auto it = index_.find(id);
    return it == index_.end() ? nullptr : &champions_[it->second];
}

// ---------------------------------------------------------------- items

void ItemDatabase::LoadFromDataDragon(const Json& itemJson) {
    if (!itemJson.is_object() || !itemJson.contains("data") || !itemJson["data"].is_object())
        throw std::runtime_error("item.json has no 'data' object");

    std::map<std::string, Item> out;
    for (auto it = itemJson["data"].begin(); it != itemJson["data"].end(); ++it) {
        const std::string id = it.key();
        const Json& j = it.value();
        if (!IsSafeId(id) || !j.is_object()) continue;

        Item item;
        item.id = id;
        item.name = JStr(j, "name");
        item.plaintext = JStr(j, "plaintext");
        if (item.name.empty()) continue;

        const Json maps = j.contains("maps") ? j["maps"] : Json::object();
        item.sr = JBool(maps, "11");
        item.aram = JBool(maps, "12");
        if (!item.sr && !item.aram) continue;

        // champion-specific items, Ornn upgrades and transformed items are never valid random picks
        if (!JStr(j, "requiredChampion").empty() || !JStr(j, "requiredAlly").empty()) continue;
        if (JInt(j, "specialRecipe", 0) != 0) continue;
        if (JBool(j, "hideFromAll", false)) continue;

        item.tags = StringArray(j, "tags");
        if (Contains(item.tags, "Consumable") || Contains(item.tags, "Trinket")) continue;

        const Json gold = j.contains("gold") ? j["gold"] : Json::object();
        item.goldTotal = static_cast<int>(JInt(gold, "total", 0));
        const bool purchasable = JBool(gold, "purchasable", false);
        const bool inStore = JBool(j, "inStore", true);
        const auto from = StringArray(j, "from");
        const auto into = StringArray(j, "into");

        // Support quest upgrades (built from Bounty of Worlds, id 3867)
        if (Contains(from, "3867")) {
            item.category = ItemCategory::Support;
            out[id] = std::move(item);
            continue;
        }
        if (!purchasable || !inStore) continue;

        if (Contains(item.tags, "Boots")) {
            // tier-2 boots are the ones built directly from basic Boots (1001)
            if (Contains(from, "1001")) {
                item.category = ItemCategory::Boots;
                out[id] = std::move(item);
            }
            continue;
        }

        // completed (legendary) items: nothing builds out of them and they cost a full item's worth
        if (into.empty() && item.goldTotal >= 2000) {
            item.category = ItemCategory::Legendary;
            out[id] = std::move(item);
        }
    }
    if (out.empty()) throw std::runtime_error("item.json contains no usable items");
    items_ = std::move(out);
}

const Item* ItemDatabase::Find(const std::string& id) const {
    auto it = items_.find(id);
    return it == items_.end() ? nullptr : &it->second;
}

std::vector<const Item*> ItemDatabase::Pool(ItemCategory cat, GameMode mode) const {
    std::vector<const Item*> out;
    std::set<std::string> names; // some items exist under several ids; keep one of each
    for (const auto& [id, item] : items_) {
        if (item.category != cat) continue;
        if (mode == GameMode::SummonersRift ? !item.sr : !item.aram) continue;
        if (!names.insert(item.name).second) continue;
        out.push_back(&item);
    }
    return out;
}

} // namespace lol
