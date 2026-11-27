#include "AssetPath.h"

#include <vector>

namespace lol {

namespace {
std::vector<std::string> Split(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == '/') { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

bool IsVersion(const std::string& s) {
    if (s.empty() || s.size() > 24 || s.front() == '.' || s.back() == '.') return false;
    for (char c : s)
        if (!((c >= '0' && c <= '9') || c == '.')) return false;
    return true;
}

// file name: [A-Za-z0-9_]+ "." (png|jpg)
bool IsFileName(const std::string& s, const char* ext) {
    const std::string e = std::string(".") + ext;
    if (s.size() <= e.size() || s.size() > 80 || s.compare(s.size() - e.size(), e.size(), e) != 0) return false;
    for (size_t i = 0; i < s.size() - e.size(); ++i) {
        const char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}
} // namespace

bool IsValidAssetPath(const std::string& path) {
    if (path.size() > 160) return false;
    const auto p = Split(path);
    if (p.size() == 5 && p[0] == "cdn" && IsVersion(p[1]) && p[2] == "img")
        return (p[3] == "champion" || p[3] == "item" || p[3] == "profileicon") && IsFileName(p[4], "png");
    if (p.size() == 5 && p[0] == "cdn" && p[1] == "img" && p[2] == "champion")
        return (p[3] == "splash" || p[3] == "loading" || p[3] == "centered") && IsFileName(p[4], "jpg");
    return false;
}

std::string VersionlessTail(const std::string& path) {
    const auto p = Split(path);
    if (p.size() == 5 && p[0] == "cdn" && IsVersion(p[1])) return p[2] + "/" + p[3] + "/" + p[4];
    return {};
}

std::string AssetContentType(const std::string& path) {
    return (path.size() > 4 && path.compare(path.size() - 4, 4, ".jpg") == 0) ? "image/jpeg" : "image/png";
}

} // namespace lol
