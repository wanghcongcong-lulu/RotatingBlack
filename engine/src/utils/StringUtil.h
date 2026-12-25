#pragma once

#include <string>
#include <vector>
#include <filesystem>
#include <cstdint>

namespace wcc {

std::wstring Utf8ToWide(const std::string& utf8);
std::string WideToUtf8(const std::wstring& wide);

std::string ToLowerAscii(const std::string& s);
std::string Trim(const std::string& s);

std::string CurrentIsoTimestamp();
std::string GenerateId(const std::string& prefix = "wp");
std::string GenerateUuidV4();
std::string SanitizeId(const std::string& raw);

// Call once before starting any workers, only in test executables or smoke mode.
bool UseIsolatedTestDirectory();
std::filesystem::path GetAppDataDir();
std::filesystem::path GetWallpapersDir();
std::filesystem::path GetCacheDir();
std::filesystem::path GetDownloadsCacheDir();
std::filesystem::path GetThumbnailsCacheDir();
std::filesystem::path GetExecutableDir();

// Computes lowercase 64-char hex SHA-256 of a file using Windows CNG (bcrypt)
bool ComputeFileSha256Hex(const std::filesystem::path& filePath, std::string& outHex, std::string& outError);

// Returns e.g. "Windows 11 (Build 26300)"
std::string GetWindowsBuildString();
uint32_t GetWindowsBuildNumber();

// Converts a local file path inside GetAppDataDir() into https://data.wallpapercc.local/...
std::string LocalPathToDataUrl(const std::filesystem::path& filePath);

// Resolves a relative or absolute URL against a base URL
std::string ResolveUrl(const std::string& baseUrl, const std::string& maybeRelative);

// Converts a local filesystem path to a file:/// URL suitable for Media Foundation
std::wstring PathToFileUrl(const std::filesystem::path& path);

} // namespace wcc
