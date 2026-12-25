#include "system/AppUpdate.h"
#include "utils/StringUtil.h"
#include <windows.h>
#include <shellapi.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <array>
#include <fstream>
#include <regex>
#include <memory>
#include <chrono>

namespace wcc {
namespace {
constexpr char PublicXY[] = "8640e8a1c696d0c0bd8de768f4446a9a7021c49b5c7529d8a8adfa783d185d7b2a7dca06d23a630208140e9698319b087d595974687d61c229a1d136b235a15b";
constexpr auto Limit = 128 * 1024 * 1024;
bool decode(const std::string& hex, BYTE* dst, size_t n) {
    if (hex.size()!=n*2) return false;
    for (size_t i=0;i<hex.size();i++) {
        auto c=hex[i];
        int v=c>='0' && c<='9' ? c-'0' : c>='a' && c<='f' ? c-'a'+10 : -1;
        if (v<0) return false;
        if (i%2) dst[i/2] |= BYTE(v); else dst[i/2]=BYTE(v<<4);
    }
    return true;
}
bool parseVersion(const std::string& s, std::array<int,3>& out) {
    static const std::regex pattern(R"(^(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})$)");
    std::smatch match;
    if (s.size()>29 || !std::regex_match(s,match,pattern)) return false;
    for (int i=0;i<3;i++) out[i]=std::stoi(match[i+1].str());
    return true;
}
bool checkSignature(std::string data, const std::string& signature) {
    BYTE sig[64], hash[32];
    struct { BCRYPT_ECCKEY_BLOB header; BYTE xy[64]; } pub = {{BCRYPT_ECDSA_PUBLIC_P256_MAGIC,32},{}};
    if (!decode(PublicXY,pub.xy,64) || !decode(signature,sig,64)) return false;
    BCRYPT_ALG_HANDLE ecdsa=nullptr,sha=nullptr;
    BCRYPT_KEY_HANDLE key=nullptr;
    bool ok=BCryptOpenAlgorithmProvider(&sha,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
        BCryptHash(sha,nullptr,0,reinterpret_cast<PUCHAR>(data.data()),ULONG(data.size()),hash,32)>=0 &&
        BCryptOpenAlgorithmProvider(&ecdsa,BCRYPT_ECDSA_P256_ALGORITHM,nullptr,0)>=0 &&
        BCryptImportKeyPair(ecdsa,nullptr,BCRYPT_ECCPUBLIC_BLOB,&key,reinterpret_cast<PUCHAR>(&pub),sizeof pub,0)>=0 &&
        BCryptVerifySignature(key,nullptr,hash,32,sig,64,0)>=0;
    if (key) BCryptDestroyKey(key);
    if (sha) BCryptCloseAlgorithmProvider(sha,0);
    if (ecdsa) BCryptCloseAlgorithmProvider(ecdsa,0);
    return ok;
}
using Internet = std::unique_ptr<void,decltype(&WinHttpCloseHandle)>;
}
bool AppUpdate::Authentic(const Json& m, const std::string& current) {
    try {
        const auto version=m.at("version").get<std::string>();
        const auto sha=m.at("sha256").get<std::string>();
        std::array<int,3> installed{},next{};
        BYTE digest[32];
        if (m.at("platform")!="windows-x64" || !m.at("size").is_number_integer() ||
            !parseVersion(current,installed) || !parseVersion(version,next) || next<=installed ||
            !decode(sha,digest,32)) return false;
        const auto size=m.at("size").get<int64_t>();
        if (size<1 || size>Limit) return false;
        return checkSignature("RotatingBlack-Update-v1\nwindows-x64\n"+version+"\n"+std::to_string(size)+"\n"+sha+"\n",m.at("signature").get<std::string>());
    } catch (...) { return false; }
}
bool AppUpdate::Matches(const Json& m, const std::filesystem::path& p) {
    std::error_code ec;
    std::string sha,error;
    return std::filesystem::file_size(p,ec)==m.at("size").get<uint64_t>() && !ec &&
           ComputeFileSha256Hex(p,sha,error) && sha==m.at("sha256").get<std::string>();
}
void AppUpdate::State(const char* phase, const char* message) {
    std::lock_guard l(lock_);
    state_["phase"]=phase;
    state_["message"]=message;
}
AppUpdate::Json AppUpdate::Status() const {
    std::lock_guard l(lock_);
    return state_;
}
void AppUpdate::Discard() {
    if (package_.empty()) return;
    std::error_code ec;
    std::filesystem::remove(package_,ec);
    std::filesystem::remove(package_.parent_path(),ec); // empty, per-attempt directory only
    package_.clear();
}
AppUpdate::~AppUpdate() { Shutdown(); }
void AppUpdate::Shutdown() {
    worker_.request_stop();
    if (worker_.joinable()) worker_.join();
    if (Status().at("phase")!="installing") Discard();
}
AppUpdate::Json AppUpdate::Start(const Json& m, std::string& error) {
    const auto phase=Status().at("phase");
    if (phase=="downloading" || phase=="verifying" || phase=="cancelling" || phase=="installing") {
        error="已有更新任务，请稍候。"; return nullptr;
    }
    if (!Authentic(m,WALLPAPERCC_VERSION)) {error="更新签名或版本无效，已停止更新。";return nullptr;}
    if (!std::filesystem::exists(GetExecutableDir()/L"unins000.exe")) {
        error="当前为便携版或开发版。请使用安装版开启在线更新。";return nullptr;
    }
    Shutdown();
    release_=m;
    const auto folder=std::filesystem::temp_directory_path() / (L"RotatingBlack-update-"+Utf8ToWide(GenerateUuidV4()));
    if (!std::filesystem::create_directory(folder)) {error="无法创建更新目录，请检查磁盘空间。";return nullptr;}
    package_=folder/L"RotatingBlack-Setup.exe";
    { std::lock_guard l(lock_); state_={{"phase","downloading"},{"received",0},{"message",""}}; }
    try {
        worker_=std::jthread([this](std::stop_token stop) {
            try { Download(release_,package_,stop); }
            catch (...) { State("error","无法保存更新，请检查网络和磁盘空间。"); }
            std::lock_guard l(lock_);
            if (stop.stop_requested()) state_["phase"]="cancelled";
            if (state_.at("phase")!="ready") Discard();
        });
    } catch (...) { Discard();State("error","无法创建更新任务。"); }
    return Status();
}
AppUpdate::Json AppUpdate::Cancel() {
    { std::lock_guard l(lock_);
      if (state_.at("phase")=="downloading" || state_.at("phase")=="verifying" || state_.at("phase")=="cancelling") {
          worker_.request_stop(); state_["phase"]="cancelling"; return state_;
      }
    }
    if (Status().at("phase")=="ready") {Shutdown();State("cancelled");}
    return Status();
}
void AppUpdate::Download(const Json& m, const std::filesystem::path& path, std::stop_token stop) {
    const auto size=m.at("size").get<DWORD>();
    auto fail=[&]{State("error","未能下载完整更新，请检查网络后重试。");};
    if (stop.stop_requested()) return State("cancelled");
    auto route=L"/updates/windows/"+Utf8ToWide(m.at("version").get<std::string>())+L".bin";
    Internet session(WinHttpOpen(L"RotatingBlack-Update/1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0), WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(),6000,8000,10000,15000)) return fail();
    Internet conn(WinHttpConnect(session.get(),L"rotating-black.pages.dev",INTERNET_DEFAULT_HTTPS_PORT,0),WinHttpCloseHandle);
    if (!conn) return fail();
    Internet req(WinHttpOpenRequest(conn.get(),L"GET",route.c_str(),nullptr,WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE),WinHttpCloseHandle);
    DWORD disabled=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES;
    if (!req || !WinHttpSetOption(req.get(),WINHTTP_OPTION_DISABLE_FEATURE,&disabled,sizeof disabled) ||
        !WinHttpSendRequest(req.get(),L"X-RotatingBlack-Update: 1\r\n",DWORD(-1L),nullptr,0,0,0) ||
        !WinHttpReceiveResponse(req.get(),nullptr)) return fail();
    DWORD status=0,n=sizeof status,length=0;
    if (!WinHttpQueryHeaders(req.get(),WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&n,nullptr) ||
        status!=200 || !WinHttpQueryHeaders(req.get(),WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&length,&n,nullptr) ||
        length!=size) return fail();
    std::ofstream file(path,std::ios::binary);
    std::array<char,65536> buf;
    DWORD received=0;
    const auto until=std::chrono::steady_clock::now()+std::chrono::minutes(20);
    for (;;) {
        if (stop.stop_requested()) return State("cancelled");
        DWORD count=0;
        if (std::chrono::steady_clock::now()>until || !WinHttpReadData(req.get(),buf.data(),DWORD(buf.size()),&count)) return fail();
        if (!count) break;
        if (count>size-received) return fail();
        if (!file.write(buf.data(),count)) return State("error","无法写入安装包，请检查磁盘空间。");
        received+=count;
        std::lock_guard l(lock_);
        state_["received"]=received;
    }
    file.close();
    if (!file || received!=size) return fail();
    if (stop.stop_requested()) return State("cancelled");
    State("verifying");
    if (!Matches(m,path)) return State("error","安装包校验失败，已停止更新。");
    State("ready");
}
bool AppUpdate::Install(std::string& error) {
    if (Status().at("phase")!="ready") {error="更新尚未就绪。";return false;}
    if (worker_.joinable()) worker_.join();
    // Deny writes and replacement between the last hash check and setup startup.
    HANDLE guard=CreateFileW(package_.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (guard==INVALID_HANDLE_VALUE || !Authentic(release_,WALLPAPERCC_VERSION) || !Matches(release_,package_)) {
        if (guard!=INVALID_HANDLE_VALUE) CloseHandle(guard);
        Discard();State("error","安装包校验失败。");error="安装包校验失败。";return false;
    }
    const auto args=L"/SILENT /NORESTART /RBUPDATE=1 /DIR=\""+GetExecutableDir().wstring()+L"\"";
    SHELLEXECUTEINFOW info{sizeof info};
    info.fMask=SEE_MASK_NOASYNC;
    info.lpVerb=L"open"; info.lpFile=package_.c_str(); info.lpParameters=args.c_str();
    info.nShow=SW_SHOWNORMAL;
    bool launched=!!ShellExecuteExW(&info);
    CloseHandle(guard);
    if (!launched) {error="未能启动安装程序，当前版本已保留。"; State("error",error.c_str());Discard();return false;}
    State("installing");
    return true;
}
}

