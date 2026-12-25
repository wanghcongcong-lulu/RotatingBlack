#include "core/DataLocation.h"
#include "core/WallpaperFiles.h"
#include "utils/StringUtil.h"
#include <windows.h>
#include <shlobj.h>
#include <sddl.h>
#include <fstream>
#include <stdexcept>

namespace wcc {
namespace fs = std::filesystem;
namespace {
std::string notice;
void require(bool ok) {
    if (!ok) throw std::runtime_error("Unable to migrate data safely");
}
std::wstring UserSid() {
    HANDLE token{};
    require(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) != 0);
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> data(size);
    bool ok = GetTokenInformation(token, TokenUser, data.data(), size, &size) != 0;
    CloseHandle(token);
    require(ok);
    LPWSTR str{};
    require(ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(data.data())->User.Sid, &str) != 0);
    std::wstring sid(str);
    LocalFree(str);
    return sid;
}
void Plain(const fs::path& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    require(a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_REPARSE_POINT));
}
void CopyVerified(const fs::path& src, const fs::path& dest) {
    Plain(src);
    require(fs::is_regular_file(src));
    fs::create_directories(dest.parent_path());
    require(fs::copy_file(src,dest));
    std::string a,b,err;
    require(ComputeFileSha256Hex(src,a,err) && ComputeFileSha256Hex(dest,b,err) && a == b);
}
void CopyTree(const fs::path& src, const fs::path& dest, bool webPreferences = false) {
    if (!fs::exists(src)) return;
    Plain(src);
    fs::create_directories(dest);
    for (const auto& entry : fs::directory_iterator(src)) {
        // The LevelDB lock belongs to a process, never to the migrated profile.
        if (webPreferences && entry.path().filename() == L"LOCK") continue;
        Plain(entry.path());
        const auto target = dest / entry.path().filename();
        if (entry.is_directory()) CopyTree(entry.path(),target,webPreferences);
        else CopyVerified(entry.path(),target);
    }
}
void UpdateLibrary(const fs::path& oldRoot,const fs::path& stage,const fs::path& target) {
    const auto file = stage / L"library.json";
    if (!fs::exists(file)) return;
    std::ifstream in(file,std::ios::binary);
    auto entries=json::parse(in);
    in.close();
    require(entries.is_array());
    for (auto& entry : entries) {
        require(entry.is_object());
        for (const auto* field : {"localPath","thumbnailPath"}) {
            if (!entry.contains(field) || !entry[field].is_string()) continue;
            const fs::path path=Utf8ToWide(entry[field].get<std::string>());
            if (!path.is_absolute() || path.lexically_normal()!=path) continue;
            const auto rel=path.lexically_relative(oldRoot);
            if (rel.empty() || rel.is_absolute() || (*rel.begin()!=L"wallpapers" && *rel.begin()!=L"cache")) continue;
            // Keep missing managed entries repairable at their new location, but
            // never assign deletion rights to an absent or replaced original.
            if (fs::exists(path)) require(fs::exists(stage / rel));
            entry[field]=WideToUtf8((target / rel).wstring());
            if (std::string(field)=="localPath" && entry.contains("fileIdentity") &&
                entry["fileIdentity"]==WallpaperFileIdentity(path) && entry["fileIdentity"]!="") {
                const auto identity=WallpaperFileIdentity(stage / rel);
                require(!identity.empty());
                entry["fileIdentity"]=identity;
            }
        }
        const auto id=entry.value("id","");
        if (id.empty() || SanitizeId(id)!=id) continue;
        for (const auto* group : {"installFiles","webFiles"}) {
            if (!entry.contains(group)) continue;
            require(entry[group].is_object());
            auto dir=stage / "wallpapers" / Utf8ToWide(id);
            if (std::string(group)=="webFiles") dir/=L"web";
            for (auto& [name,identity] : entry[group].items()) {
                const fs::path rel=Utf8ToWide(name);
                require(!rel.empty() && !rel.has_root_path() && rel.lexically_normal()==rel &&
                        *rel.begin()!=L".." && rel.native().find(L':')==std::wstring::npos);
                if (fs::exists(dir / rel) && identity!="" &&
                    identity==WallpaperFileIdentity(oldRoot / dir.lexically_relative(stage) / rel)) {
                    auto fresh=WallpaperFileIdentity(dir / rel);
                    require(!fresh.empty());
                    identity=fresh;
                }
            }
        }
    }
    std::ofstream out(file,std::ios::binary|std::ios::trunc);
    out<<entries.dump(2);
    out.close(); require(out.good());
}
}
std::string DataLocationNotice() { return notice; }

// Called once under the single-instance mutex. Never merge two libraries or delete the source.
fs::path PrepareDataDirectory(const fs::path& oldRoot,const fs::path& target) {
    notice.clear();
    const auto marker=L".rotating-black-profile";
    if (fs::exists(target)) {
        Plain(target.parent_path()); Plain(target);
        require(fs::is_regular_file(target / marker));
        return target;
    }
    const auto stage=target.parent_path()/Utf8ToWide(GenerateId("migrating"));
    bool owned=false;
    try {
        fs::create_directories(target.parent_path());
        Plain(target.parent_path());
        owned=fs::create_directory(stage);
        require(owned);
        if (!oldRoot.empty() && fs::exists(oldRoot)) {
            Plain(oldRoot);
            for (const auto* name : {L"settings.json",L"playlists.json",L"library.json",L"settings.json.pre-1.6",L"playlists.json.pre-1.6"}) {
                if (fs::exists(oldRoot/name)) CopyVerified(oldRoot/name,stage/name);
            }
            CopyTree(oldRoot/L"wallpapers",stage/L"wallpapers");
            CopyTree(oldRoot/L"cache",stage/L"cache");
            // Keep the panel's local preferences. Chromium GPU caches, cookies and locks
            // are intentionally left behind and a fresh WebView profile is created.
            const fs::path prefs=L"WebView2Data/MainUiEnv/EBWebView/Default/Local Storage";
            if (fs::exists(oldRoot / prefs)) {
                auto dir=oldRoot;
                for (const auto& component : prefs) {dir/=component;Plain(dir);}
                CopyTree(oldRoot / prefs, stage / prefs, true);
            }
            for (const auto* name : {L"settings.json",L"playlists.json"}) {
                if (!fs::exists(stage/name)) continue;
                std::ifstream input(stage/name,std::ios::binary);
                require(json::parse(input).is_object());
            }
            UpdateLibrary(oldRoot,stage,target);
            notice="旧版壁纸库和设置已复制并校验，原目录仍保留备份。";
        }
        std::ofstream out(stage / marker,std::ios::binary);
        out<<"Rotating Black profile v1\n";out.close();require(out.good());
        fs::rename(stage,target);
        return target;
    } catch (...) {
        std::error_code ignored;
        if (owned) fs::remove_all(stage,ignored);
        if (oldRoot.empty()) throw;
        notice="安装目录不可写、空间不足或迁移校验失败。已保留原库并继续使用下方目录。";
        return oldRoot;
    }
}
fs::path SelectDataDirectory() {
    PWSTR folder{};
    fs::path old;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&folder)) && folder) {
        const fs::path local(folder);
        CoTaskMemFree(folder);
        old=local/L"WallpaperCC";
        if (!fs::exists(old)) old=local/L"RotatingBlack"/L"Data";
    }
    return PrepareDataDirectory(old,GetExecutableDir()/L"Data"/UserSid());
}
}
