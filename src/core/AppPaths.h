#pragma once
#include <string>

namespace tb::paths {

std::wstring ExePath();
std::wstring ExeDir();

// A folder named "data" next to the exe selects portable mode (6.1).
bool IsPortable();

std::wstring DataDir();
std::wstring JsonPath();
std::wstring LinksDir();
std::wstring IconsDir();
std::wstring ItemLinkPath(const std::wstring& itemId);
std::wstring IconCachePath(const std::wstring& itemId, int px);

bool EnsureDir(const std::wstring& dir);
bool EnsureDataDirs();

bool FileExists(const std::wstring& path);
bool DirExists(const std::wstring& path);

// A launch target may be a file or a folder; both are valid.
bool TargetExists(const std::wstring& path);

} // namespace tb::paths
