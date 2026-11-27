// AssetPath.h - validation for image requests proxied to Data Dragon.
//
// The page loads artwork from https://img.lolroulette/<path>; the host maps <path> 1:1 to
// https://ddragon.leagueoflegends.com/<path> and to a file in the local image cache. Only the
// shapes below are accepted, so a page can never make the host fetch or read arbitrary files.
#pragma once

#include <string>

namespace lol {

// Accepts e.g. "cdn/16.23.1/img/champion/Ahri.png", "cdn/16.23.1/img/item/3031.png",
// "cdn/img/champion/splash/Ahri_0.jpg", "cdn/img/champion/loading/Ahri_0.jpg", "cdn/img/champion/centered/Ahri_0.jpg".
bool IsValidAssetPath(const std::string& path);

// For versioned paths returns the part after the version ("img/champion/Ahri.png") so an older
// patch's cached copy can be used offline; empty for unversioned paths.
std::string VersionlessTail(const std::string& path);

// "image/png" | "image/jpeg"
std::string AssetContentType(const std::string& path);

} // namespace lol
