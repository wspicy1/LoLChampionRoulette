#include "Lanes.h"

#include <algorithm>
#include <unordered_map>

namespace lol {

std::string LaneToCode(Lane lane) {
    switch (lane) {
    case Lane::Top: return "TOP";
    case Lane::Jungle: return "JUNGLE";
    case Lane::Mid: return "MID";
    case Lane::Adc: return "ADC";
    case Lane::Support: return "SUPPORT";
    }
    return "TOP";
}

std::string LaneToDisplay(Lane lane) {
    switch (lane) {
    case Lane::Top: return "Top";
    case Lane::Jungle: return "Jungle";
    case Lane::Mid: return "Mid";
    case Lane::Adc: return "ADC";
    case Lane::Support: return "Support";
    }
    return "Top";
}

std::optional<Lane> LaneFromCode(std::string_view code) {
    if (code == "TOP") return Lane::Top;
    if (code == "JUNGLE") return Lane::Jungle;
    if (code == "MID") return Lane::Mid;
    if (code == "ADC") return Lane::Adc;
    if (code == "SUPPORT") return Lane::Support;
    return std::nullopt;
}

bool MaskHas(LaneMask m, Lane l) { return (m & LaneBit(l)) != 0; }

std::vector<Lane> MaskToLanes(LaneMask m) {
    std::vector<Lane> out;
    for (Lane l : kAllLanes)
        if (MaskHas(m, l)) out.push_back(l);
    return out;
}

namespace {
constexpr LaneMask T = LaneBit(Lane::Top);
constexpr LaneMask J = LaneBit(Lane::Jungle);
constexpr LaneMask M = LaneBit(Lane::Mid);
constexpr LaneMask A = LaneBit(Lane::Adc);
constexpr LaneMask S = LaneBit(Lane::Support);

// Keys are Data Dragon champion ids (the "id" field, e.g. "MonkeyKing" for Wukong).
// Each champion lists the lanes in which it is a reasonable, commonly played pick.
const std::unordered_map<std::string, LaneMask>& Table() {
    static const std::unordered_map<std::string, LaneMask> table = {
        {"Aatrox", T}, {"Ahri", M}, {"Akali", M | T}, {"Akshan", M | T}, {"Alistar", S},
        {"Ambessa", T | J}, {"Amumu", J | S}, {"Anivia", M}, {"Annie", M | S}, {"Aphelios", A},
        {"Ashe", A | S}, {"AurelionSol", M}, {"Aurora", M | T}, {"Azir", M}, {"Bard", S},
        {"Belveth", J}, {"Blitzcrank", S}, {"Brand", S | M | J}, {"Braum", S}, {"Briar", J},
        {"Caitlyn", A}, {"Camille", T}, {"Cassiopeia", M}, {"Chogath", T | M}, {"Corki", M | A},
        {"Darius", T}, {"Diana", J | M}, {"Draven", A}, {"DrMundo", T | J}, {"Ekko", J | M},
        {"Elise", J}, {"Evelynn", J}, {"Ezreal", A}, {"Fiddlesticks", J | S}, {"Fiora", T},
        {"Fizz", M}, {"Galio", M | S}, {"Gangplank", T}, {"Garen", T}, {"Gnar", T},
        {"Gragas", J | T | M}, {"Graves", J}, {"Gwen", T | J}, {"Hecarim", J}, {"Heimerdinger", M | T | S},
        {"Hwei", M | S}, {"Illaoi", T}, {"Irelia", T | M}, {"Ivern", J}, {"Janna", S},
        {"JarvanIV", J}, {"Jax", T | J}, {"Jayce", T | M}, {"Jhin", A}, {"Jinx", A},
        {"Kaisa", A}, {"Kalista", A}, {"Karma", S | M}, {"Karthus", J | M}, {"Kassadin", M},
        {"Katarina", M}, {"Kayle", T | M}, {"Kayn", J}, {"Kennen", T}, {"Khazix", J},
        {"Kindred", J}, {"Kled", T}, {"KogMaw", A}, {"KSante", T}, {"Leblanc", M},
        {"LeeSin", J}, {"Leona", S}, {"Lillia", J}, {"Lissandra", M}, {"Locke", M},
        {"Lucian", A | M}, {"Lulu", S}, {"Lux", S | M}, {"Malphite", T | S}, {"Malzahar", M},
        {"Maokai", S | J | T}, {"MasterYi", J}, {"Mel", M | S}, {"Milio", S}, {"MissFortune", A},
        {"MonkeyKing", J | T}, {"Mordekaiser", T}, {"Morgana", S | J}, {"Naafiri", M | J}, {"Nami", S},
        {"Nasus", T}, {"Nautilus", S}, {"Neeko", M | S}, {"Nidalee", J}, {"Nilah", A},
        {"Nocturne", J}, {"Nunu", J}, {"Olaf", T | J}, {"Orianna", M}, {"Ornn", T},
        {"Pantheon", T | J | M | S}, {"Poppy", T | J | S}, {"Pyke", S}, {"Qiyana", M | J}, {"Quinn", T},
        {"Rakan", S}, {"Rammus", J}, {"RekSai", J}, {"Rell", S}, {"Renata", S},
        {"Renekton", T}, {"Rengar", J | T}, {"Riven", T}, {"Rumble", T | M | J}, {"Ryze", M | T},
        {"Samira", A}, {"Sejuani", J}, {"Senna", S | A}, {"Seraphine", S | M | A}, {"Sett", T | S},
        {"Shaco", J | S}, {"Shen", T | S}, {"Shyvana", J}, {"Singed", T}, {"Sion", T},
        {"Sivir", A}, {"Skarner", J | T}, {"Smolder", A | M}, {"Sona", S}, {"Soraka", S},
        {"Swain", S | M | A}, {"Sylas", M | J}, {"Syndra", M}, {"TahmKench", S | T}, {"Taliyah", J | M},
        {"Talon", M | J}, {"Taric", S}, {"Teemo", T}, {"Thresh", S}, {"Tristana", A | M},
        {"Trundle", T | J}, {"Tryndamere", T}, {"TwistedFate", M}, {"Twitch", A | J}, {"Udyr", J | T},
        {"Urgot", T}, {"Varus", A}, {"Vayne", A | T}, {"Veigar", M | S}, {"Velkoz", S | M},
        {"Vex", M}, {"Vi", J}, {"Viego", J}, {"Viktor", M}, {"Vladimir", M | T},
        {"Volibear", T | J}, {"Warwick", J | T}, {"Xayah", A}, {"Xerath", S | M}, {"XinZhao", J},
        {"Yasuo", M | T | A}, {"Yone", M | T}, {"Yorick", T}, {"Yunara", A}, {"Yuumi", S},
        {"Zaahen", T | J}, {"Zac", J}, {"Zed", M}, {"Zeri", A}, {"Ziggs", A | M},
        {"Zilean", S | M}, {"Zoe", M}, {"Zyra", S},
    };
    return table;
}
} // namespace

LaneMask BuiltInLanesFor(std::string_view championId) {
    const auto& t = Table();
    auto it = t.find(std::string(championId));
    return it == t.end() ? 0u : it->second;
}

LaneMask LanesFromTags(const std::vector<std::string>& tags) {
    auto has = [&](const char* tag) { return std::find(tags.begin(), tags.end(), tag) != tags.end(); };
    const std::string primary = tags.empty() ? std::string() : tags.front();
    LaneMask m = 0;
    if (primary == "Marksman") m |= A;
    if (primary == "Support") m |= S;
    if (primary == "Mage") m |= M;
    if (primary == "Assassin") m |= M | J;
    if (primary == "Fighter") m |= T | J;
    if (primary == "Tank") m |= T | (has("Support") ? S : J);
    if (has("Support")) m |= S;
    if (has("Marksman") && primary != "Mage") m |= A;
    return m == 0 ? (T | J | M | A | S) : m;
}

LaneMask ParseLaneList(const std::vector<std::string>& codes) {
    LaneMask m = 0;
    for (const auto& c : codes)
        if (auto l = LaneFromCode(c)) m |= LaneBit(*l);
    return m;
}

} // namespace lol
