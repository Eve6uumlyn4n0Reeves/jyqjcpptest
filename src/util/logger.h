#pragma once

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <string_view>

namespace util {

enum class LogLevel {
  kTrace = 0,
  kDebug = 1,
  kInfo = 2,
  kWarn = 3,
  kError = 4,
  kFatal = 5,
};

LogLevel ParseLogLevel(std::string_view text, bool& ok);
const char* LogLevelName(LogLevel level);

class Logger {
 public:
  static void Initialize(LogLevel level);
  static void SetLevel(LogLevel level);
  static LogLevel GetLevel();

  static void Log(LogLevel level, const char* fmt, ...);
  static void Logv(LogLevel level, const char* fmt, std::va_list args);
  static void Flush();
  static void Shutdown();

 private:
  static void Emit(LogLevel level, const char* message);
};

}  // namespace util

#define LOG_TRACE(fmt, ...) \
  ::util::Logger::Log(::util::LogLevel::kTrace, (fmt) __VA_OPT__(, ) __VA_ARGS__)
#define LOG_DEBUG(fmt, ...) \
  ::util::Logger::Log(::util::LogLevel::kDebug, (fmt) __VA_OPT__(, ) __VA_ARGS__)
#define LOG_INFO(fmt, ...) \
  ::util::Logger::Log(::util::LogLevel::kInfo, (fmt) __VA_OPT__(, ) __VA_ARGS__)
#define LOG_WARN(fmt, ...) \
  ::util::Logger::Log(::util::LogLevel::kWarn, (fmt) __VA_OPT__(, ) __VA_ARGS__)
#define LOG_ERROR(fmt, ...) \
  ::util::Logger::Log(::util::LogLevel::kError, (fmt) __VA_OPT__(, ) __VA_ARGS__)
#define LOG_FATAL(fmt, ...) \
  ::util::Logger::Log(::util::LogLevel::kFatal, (fmt) __VA_OPT__(, ) __VA_ARGS__)
