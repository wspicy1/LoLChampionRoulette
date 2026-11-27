// Lanes.h - lane enumeration and the champion -> lane pool table.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lol {

enum class Lane { Top = 0, Jungle, Mid, Adc, Support };

constexpr std::array<Lane, 5> kAllLanes = {Lane::Top, Lane::Jungle, Lane::Mid, Lane::Adc, Lane::Support};

// Canonical lane codes used by the save file and the JS bridge: TOP, JUNGLE, MID, ADC, SUPPORT.
std::string LaneToCode(Lane lane);
std::string LaneToDisplay(Lane lane);
std::optional<Lane> LaneFromCode(std::string_view code);

// Bit mask of lanes (bit n == static_cast<int>(Lane)).
using LaneMask = unsigned int;
constexpr LaneMask LaneBit(Lane l) { return 1u << static_cast<unsigned>(l); }
bool MaskHas(LaneMask m, Lane l);
std::vector<Lane> MaskToLanes(LaneMask m);

// Curated lane assignments for every champion released up to patch 16.23.
// Returns 0 when the champion is not in the table.
LaneMask BuiltInLanesFor(std::string_view championId);

// Fallback used for champions released after the table was written:
// derives plausible lanes from the Data Dragon class tags.
LaneMask LanesFromTags(const std::vector<std::string>& tags);

// Parses an override string like "TOP,JUNGLE". Unknown codes are ignored.
LaneMask ParseLaneList(const std::vector<std::string>& codes);

} // namespace lol
