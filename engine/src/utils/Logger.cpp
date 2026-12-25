#include "utils/Logger.h"
#include "utils/StringUtil.h"

#include <windows.h>
#include <fstream>
#include <iostream>
#include <mutex>

namespace wcc {

namespace {
std::mutex g_logMutex;
std::ofstream g_logFile;
bool g_echoStdout = false;
bool g_initialized = false;

const char* LevelTag(LogLevel lvl) {
    switch (lvl) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info:  return "INFO ";
        case LogLevel::Warn:  return "WARN ";
        case LogLevel::Error: return "ERROR";
    }
    return "INFO ";
}
} // namespace

void Logger::Init(bool echoToStdout) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    g_echoStdout = echoToStdout;
    if (!g_initialized && !echoToStdout) {
        auto logPath = GetAppDataDir() / L"engine.log";
        std::error_code ec;
        if (std::filesystem::file_size(logPath, ec) > 4 * 1024 * 1024 && !ec) {
            std::filesystem::rename(logPath, logPath.wstring() + L".previous", ec);
        }
        g_logFile.open(logPath, std::ios::out | std::ios::app);
        g_initialized = true;
    }
}

void Logger::Log(LogLevel level, const std::string& message) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    std::string line = "[" + CurrentIsoTimestamp() + "] [" + LevelTag(level) + "] " + message;
    if (g_logFile.is_open()) {
        g_logFile << line << "\n";
        g_logFile.flush();
    }
    if (g_echoStdout) {
        std::cout << line << std::endl;
    }
    std::wstring wline = Utf8ToWide(line + "\n");
    OutputDebugStringW(wline.c_str());
}

} // namespace wcc
