#pragma once

#include <string>

namespace wcc {

enum class LogLevel {
    Debug,
    Info,
    Warn,
    Error
};

class Logger {
public:
    static void Init(bool echoToStdout = false);
    static void Log(LogLevel level, const std::string& message);

    static void Debug(const std::string& msg) { Log(LogLevel::Debug, msg); }
    static void Info(const std::string& msg)  { Log(LogLevel::Info, msg); }
    static void Warn(const std::string& msg)  { Log(LogLevel::Warn, msg); }
    static void Error(const std::string& msg) { Log(LogLevel::Error, msg); }
};

} // namespace wcc
