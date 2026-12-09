// BrewShop - logger.hpp
// Lightweight file logger writing to sdmc:/3ds/BrewShop/error.log
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdarg>
#include <cstdio>
#include <string>

namespace bsw {

enum class LogLevel : int {
    Info = 0,
    Warn = 1,
    Error = 2,
};

class Logger {
public:
    // Opens (appends to) the log file. Safe to call multiple times.
    static void Init(const std::string& filePath);

    // Closes the log file handle.
    static void Shutdown();

    // printf-style logging helpers.
    static void Log(LogLevel level, const char* fmt, ...);
    static void Info(const char* fmt, ...);
    static void Warn(const char* fmt, ...);
    static void Error(const char* fmt, ...);

    // Full path of the active log file (empty when not initialized).
    static const std::string& FilePath() { return s_filePath; }

private:
    static void Vlog(LogLevel level, const char* fmt, va_list args);

    static std::string s_filePath;
    static FILE* s_file;
};

} // namespace bsw
