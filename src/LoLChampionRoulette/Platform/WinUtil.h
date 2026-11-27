// WinUtil.h - string conversion, well-known folders and a tiny log file.
#pragma once

#include <filesystem>
#include <string>

namespace lol::win {

std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);

std::filesystem::path ExeDirectory();
// %LOCALAPPDATA%\LoLChampionRoulette (created on demand)
std::filesystem::path AppDataDirectory();
// Finds the web\ folder next to the exe, or (for development) in a parent folder.
std::filesystem::path FindWebDirectory();

void InitLog(const std::filesystem::path& file);
void Log(const std::string& line);

void OpenInShell(const std::wstring& target); // URL or folder, via the default handler

} // namespace lol::win
