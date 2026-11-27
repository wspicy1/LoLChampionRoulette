// SaveStore.h - crash-safe JSON persistence for AppState.
//
// Writes go to save.json.tmp first, the previous save is kept as save.json.bak, and the temp file
// is atomically moved over save.json. A corrupt save is quarantined (never deleted) and the backup
// is loaded instead, so a crash or a bad edit can't wipe the blacklist or the token count.
#pragma once

#include "AppState.h"

#include <filesystem>
#include <string>
#include <vector>

namespace lol {

struct LoadReport {
    bool firstRun = false;        // no save file existed
    bool recoveredFromBackup = false;
    std::string quarantinedFile;  // set when a corrupt save was moved aside
    std::vector<std::string> warnings;
};

class SaveStore {
public:
    explicit SaveStore(std::filesystem::path dataDir);

    AppState Load(LoadReport& report);
    bool Save(const AppState& state, std::string* error = nullptr);

    const std::filesystem::path& DataDir() const { return dir_; }
    std::filesystem::path SavePath() const { return dir_ / "save.json"; }

private:
    std::filesystem::path dir_;
};

// Shared file helpers (also used by the Data Dragon cache).
bool ReadTextFile(const std::filesystem::path& p, std::string& out);
bool WriteFileAtomic(const std::filesystem::path& p, const std::string& data, std::string* error = nullptr);

} // namespace lol
