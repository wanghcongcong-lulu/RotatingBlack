#include "core/DataLocation.h"
#include "utils/StringUtil.h"

#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>
#include <vector>

namespace wcc {

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::string ToLowerAscii(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

std::string CurrentIsoTimestamp() {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tmUtc{};
    gmtime_s(&tmUtc, &tt);
    char buf[32]{};
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tmUtc);
    return std::string(buf);
}

std::string GenerateId(const std::string& prefix) {
    static thread_local std::mt19937_64 rng{std::random_device{}()};
    uint64_t val = rng();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::ostringstream oss;
    oss << prefix << "-" << std::hex << (ms & 0xFFFFFFFFULL) << "-" << (val & 0xFFFFFFULL);
    return oss.str();
}

std::string GenerateUuidV4() {
    uint8_t bytes[16]{};
    if (BCryptGenRandom(nullptr, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        static thread_local std::mt19937_64 rng{std::random_device{}()};
        for (int i = 0; i < 16; ++i) bytes[i] = static_cast<uint8_t>(rng() & 0xFF);
    }
    bytes[6] = static_cast<uint8_t>((bytes[6] & 0x0F) | 0x40); // Version 4
    bytes[8] = static_cast<uint8_t>((bytes[8] & 0x3F) | 0x80); // Variant RFC 4122

    char buf[40]{};
    std::snprintf(
        buf, sizeof(buf),
        "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
        bytes[0], bytes[1], bytes[2], bytes[3],
        bytes[4], bytes[5],
        bytes[6], bytes[7],
        bytes[8], bytes[9],
        bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]
    );
    return std::string(buf);
}

std::string SanitizeId(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if (std::isalnum(c) || c == '-' || c == '_') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ' || c == '.') {
            out.push_back('-');
        }
    }
    if (out.empty()) return GenerateId("wp");
    return out;
}

namespace {
std::filesystem::path testDir;
}

bool UseIsolatedTestDirectory() {
    std::error_code ec;
    const auto root = std::filesystem::temp_directory_path(ec);
    if (ec || !root.is_absolute()) return false;
    const auto dir = root / Utf8ToWide(GenerateId("WallpaperCC-test"));
    if (!std::filesystem::create_directory(dir, ec)) return false;
    testDir = dir;
    return true;
}

std::filesystem::path GetAppDataDir() {
    if (!testDir.empty()) return testDir;
    static const auto root = SelectDataDirectory();
    return root;
}

std::filesystem::path GetWallpapersDir() {
    auto dir = GetAppDataDir() / L"wallpapers";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::filesystem::path GetCacheDir() {
    auto dir = GetAppDataDir() / L"cache";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::filesystem::path GetDownloadsCacheDir() {
    auto dir = GetCacheDir() / L"downloads";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::filesystem::path GetThumbnailsCacheDir() {
    auto dir = GetCacheDir() / L"thumbnails";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::filesystem::path GetExecutableDir() {
    wchar_t buf[MAX_PATH * 4]{};
    DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (len == 0) return std::filesystem::current_path();
    return std::filesystem::path(buf).parent_path();
}

bool ComputeFileSha256Hex(const std::filesystem::path& filePath, std::string& outHex, std::string& outError) {
    outHex.clear();
    std::ifstream ifs(filePath, std::ios::in | std::ios::binary);
    if (!ifs.is_open()) {
        outError = "无法打开文件进行 SHA-256 校验";
        return false;
    }

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status < 0) {
        outError = "BCryptOpenAlgorithmProvider(SHA256) 失败";
        return false;
    }

    DWORD objLen = 0, cbData = 0, hashLen = 0;
    status = BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cbData, 0);
    if (status >= 0) {
        status = BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen), sizeof(hashLen), &cbData, 0);
    }
    if (status < 0 || objLen == 0 || hashLen == 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        outError = "读取 SHA-256 属性失败";
        return false;
    }

    std::vector<UCHAR> hashObj(objLen);
    std::vector<UCHAR> digest(hashLen);
    status = BCryptCreateHash(hAlg, &hHash, hashObj.data(), objLen, nullptr, 0, 0);
    if (status < 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        outError = "BCryptCreateHash 失败";
        return false;
    }

    std::vector<char> buf(65536);
    while (ifs.good()) {
        ifs.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        std::streamsize got = ifs.gcount();
        if (got > 0) {
            status = BCryptHashData(hHash, reinterpret_cast<PUCHAR>(buf.data()), static_cast<ULONG>(got), 0);
            if (status < 0) {
                BCryptDestroyHash(hHash);
                BCryptCloseAlgorithmProvider(hAlg, 0);
                outError = "BCryptHashData 失败";
                return false;
            }
        }
    }

    if (ifs.bad() || !ifs.eof()) {
        BCryptDestroyHash(hHash);
        BCryptCloseAlgorithmProvider(hAlg, 0);
        outError = "读取文件失败，无法完成校验";
        return false;
    }
    status = BCryptFinishHash(hHash, digest.data(), hashLen, 0);
    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);

    if (status < 0) {
        outError = "BCryptFinishHash 失败";
        return false;
    }

    static constexpr char kHex[] = "0123456789abcdef";
    outHex.reserve(hashLen * 2);
    for (UCHAR b : digest) {
        outHex.push_back(kHex[(b >> 4) & 0x0F]);
        outHex.push_back(kHex[b & 0x0F]);
    }
    return true;
}

namespace {
struct RtlOsVersionInfoW {
    ULONG dwOSVersionInfoSize;
    ULONG dwMajorVersion;
    ULONG dwMinorVersion;
    ULONG dwBuildNumber;
    ULONG dwPlatformId;
    WCHAR szCSDVersion[128];
};

RtlOsVersionInfoW QueryRealOsVersion() {
    RtlOsVersionInfoW info{};
    info.dwOSVersionInfoSize = sizeof(info);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll) {
        using RtlGetVersionFn = LONG(WINAPI*)(RtlOsVersionInfoW*);
        auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
        if (fn && fn(&info) == 0) {
            return info;
        }
    }
    return info;
}
} // namespace

uint32_t GetWindowsBuildNumber() {
    auto info = QueryRealOsVersion();
    return static_cast<uint32_t>(info.dwBuildNumber);
}

std::string GetWindowsBuildString() {
    auto info = QueryRealOsVersion();
    std::string osName = "Windows";
    if (info.dwMajorVersion == 10 && info.dwBuildNumber >= 22000) {
        osName = "Windows 11";
    } else if (info.dwMajorVersion == 10) {
        osName = "Windows 10";
    }
    std::ostringstream oss;
    oss << osName << " (Build " << info.dwBuildNumber << ")";
    return oss.str();
}

std::string LocalPathToDataUrl(const std::filesystem::path& filePath) {
    if (filePath.empty()) return {};
    std::error_code ec;
    auto appData = std::filesystem::weakly_canonical(GetAppDataDir(), ec);
    auto target = std::filesystem::weakly_canonical(filePath, ec);
    auto rel = std::filesystem::relative(target, appData, ec);
    if (ec || rel.empty()) return {};
    std::string relStr = WideToUtf8(rel.generic_wstring());
    if (relStr.rfind("..", 0) == 0) return {};

    std::ostringstream encoded;
    for (unsigned char c : relStr) {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
            encoded << static_cast<char>(c);
        } else {
            char hex[4]{};
            std::snprintf(hex, sizeof(hex), "%%%02X", c);
            encoded << hex;
        }
    }
    return "https://data.wallpapercc.local/" + encoded.str();
}

std::string ResolveUrl(const std::string& baseUrl, const std::string& maybeRelative) {
    if (maybeRelative.empty()) return {};
    std::string lower = ToLowerAscii(maybeRelative);
    if (lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0) {
        return maybeRelative;
    }
    std::string base = baseUrl;
    while (!base.empty() && base.back() == '/') base.pop_back();
    if (maybeRelative.front() == '/') {
        return base + maybeRelative;
    }
    return base + "/" + maybeRelative;
}

std::wstring PathToFileUrl(const std::filesystem::path& path) {
    std::wstring absPath = path.wstring();
    wchar_t urlBuf[4096]{};
    DWORD len = static_cast<DWORD>(std::size(urlBuf));
    if (SUCCEEDED(UrlCreateFromPathW(absPath.c_str(), urlBuf, &len, 0))) {
        return std::wstring(urlBuf);
    }
    return absPath;
}

} // namespace wcc
