// BrewShop - logger.cpp
// Lightweight file logger writing to sdmc:/3ds/BrewShop/error.log
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#include "logger.hpp"

#include <3ds.h>

#include <cstdarg>
#include <cstring>
#include <ctime>

namespace bsw {

std::string Logger::s_filePath;
FILE* Logger::s_file = nullptr;

void Logger::Init(const std::string& filePath)
{
    if (s_file)
        fclose(s_file);
    s_file = nullptr;

    s_filePath = filePath;
    s_file = fopen(s_filePath.c_str(), "a");
    if (s_file)
        Log(LogLevel::Info, "---- BrewShop session started ----");
}

void Logger::Shutdown()
{
    if (s_file) {
        Log(LogLevel::Info, "---- BrewShop session ended ----");
        fclose(s_file);
        s_file = nullptr;
    }
}

void Logger::Vlog(LogLevel level, const char* fmt, va_list args)
{
    if (!s_file)
        return;

    char body[1024];
    vsnprintf(body, sizeof(body), fmt, args);
    body[sizeof(body) - 1] = '\0';

    time_t now = time(nullptr);
    struct tm* tmv = gmtime(&now);
    char stamp[32];
    if (tmv)
        strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", tmv);
    else
        strcpy(stamp, "1970-01-01 00:00:00");

    static const char* kTags[] = { "INFO ", "WARN ", "ERROR" };
    int idx = (level == LogLevel::Error) ? 2 : (level == LogLevel::Warn ? 1 : 0);

    fprintf(s_file, "[%s] %s - %s\n", stamp, kTags[idx], body);
    fflush(s_file);

    // Also mirror errors to the 3DS console-ish debugging aid (stdout/stderr
    // is captured when launched from a terminal via 3dslink, harmless else).
    fprintf(stderr, "[BrewShop/%s] %s\n", kTags[idx], body);
}

void Logger::Log(LogLevel level, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Vlog(level, fmt, args);
    va_end(args);
}

void Logger::Info(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Vlog(LogLevel::Info, fmt, args);
    va_end(args);
}

void Logger::Warn(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Vlog(LogLevel::Warn, fmt, args);
    va_end(args);
}

void Logger::Error(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Vlog(LogLevel::Error, fmt, args);
    va_end(args);
}

} // namespace bsw
