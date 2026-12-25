#pragma once
#include <filesystem>
#include <string>
namespace wcc {
std::filesystem::path PrepareDataDirectory(const std::filesystem::path& oldRoot,const std::filesystem::path& target);
std::filesystem::path SelectDataDirectory();
std::string DataLocationNotice();
}
