#pragma once
#include <filesystem>
#include <mutex>
#include <thread>
#include <nlohmann/json.hpp>

namespace wcc {
class AppUpdate {
    using Json = nlohmann::json;
public:
    ~AppUpdate();
    Json Start(const Json& manifest, std::string& error);
    Json Status() const;
    Json Cancel();
    bool Install(std::string& error);
    void Shutdown();
    static bool Authentic(const Json& manifest, const std::string& current);
    static bool Matches(const Json& manifest, const std::filesystem::path& file);
#ifdef WCC_TESTING
    void CheckDownload(const Json& m, const std::filesystem::path& file, std::stop_token stop) { Download(m, file, stop); }
#endif
private:
    void Download(const Json&, const std::filesystem::path&, std::stop_token);
    void State(const char* phase, const char* message = "");
    void Discard();
    mutable std::mutex lock_;
    Json state_ = {{"phase","idle"},{"received",0},{"message",""}};
    Json release_;
    std::filesystem::path package_;
    std::jthread worker_;
};
}
