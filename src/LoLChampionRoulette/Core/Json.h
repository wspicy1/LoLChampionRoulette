// Json.h - single place that pulls in the JSON library (nlohmann/json, MIT, vendored in third_party/).
#pragma once

#include <nlohmann/json.hpp>

#include <string>

namespace lol {

using Json = nlohmann::json;

// Safe accessors: return the fallback when the key is missing or has the wrong type.
inline std::string JStr(const Json& j, const char* key, const std::string& fallback = {}) {
    if (!j.is_object()) return fallback;
    auto it = j.find(key);
    return (it != j.end() && it->is_string()) ? it->get<std::string>() : fallback;
}
inline long long JInt(const Json& j, const char* key, long long fallback = 0) {
    if (!j.is_object()) return fallback;
    auto it = j.find(key);
    if (it == j.end()) return fallback;
    if (it->is_number_integer() || it->is_number_unsigned()) return it->get<long long>();
    if (it->is_number_float()) return static_cast<long long>(it->get<double>());
    return fallback;
}
inline bool JBool(const Json& j, const char* key, bool fallback = false) {
    if (!j.is_object()) return fallback;
    auto it = j.find(key);
    return (it != j.end() && it->is_boolean()) ? it->get<bool>() : fallback;
}

} // namespace lol
