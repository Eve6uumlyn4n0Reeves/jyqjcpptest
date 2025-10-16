#include "util/logger.h"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdlib>
#include <ctime>
#include <cstdio>
#include <deque>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>

namespace util {
namespace {

std::atomic<LogLevel> g_level{LogLevel::kInfo};

struct LoggerState {
  std::mutex mutex;
  std::condition_variable cv;
  std::deque<std::pair<LogLevel, std::string>> queue;
  bool worker_started = false;
  bool stop_requested = false;
  std::thread worker;
};

LoggerState& GetLoggerState() {
  static LoggerState state;
  return state;
}

const char* LevelToString(LogLevel level) {
  switch (level) {
    case LogLevel::kTrace:
      return "TRACE";
    case LogLevel::kDebug:
      return "DEBUG";
    case LogLevel::kInfo:
      return "INFO";
    case LogLevel::kWarn:
      return "WARN";
    case LogLevel::kError:
      return "ERROR";
    case LogLevel::kFatal:
      return "FATAL";
  }
  return "UNKNOWN";
}

bool Enabled(LogLevel level) {
  return static_cast<int>(level) >= static_cast<int>(g_level.load(std::memory_order_relaxed));
}

std::string FormatTimestamp() {
  using clock = std::chrono::system_clock;
  auto now = clock::now();
  auto secs = clock::to_time_t(now);
  std::tm tm_now{};
  gmtime_r(&secs, &tm_now);
  auto micros = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()) %
                std::chrono::seconds(1);

  std::ostringstream oss;
  oss << std::put_time(&tm_now, "%Y-%m-%dT%H:%M:%S");
  oss << '.' << std::setw(6) << std::setfill('0') << micros.count() << "Z";
  return oss.str();
}

}  // namespace

LogLevel ParseLogLevel(std::string_view text, bool& ok) {
  ok = true;
  if (text == "trace") return LogLevel::kTrace;
  if (text == "debug") return LogLevel::kDebug;
  if (text == "info") return LogLevel::kInfo;
  if (text == "warn" || text == "warning") return LogLevel::kWarn;
  if (text == "error") return LogLevel::kError;
  if (text == "fatal") return LogLevel::kFatal;
  ok = false;
  return LogLevel::kInfo;
}

const char* LogLevelName(LogLevel level) {
  return LevelToString(level);
}

void Logger::Initialize(LogLevel level) {
  g_level.store(level, std::memory_order_relaxed);
  auto& state = GetLoggerState();
  std::lock_guard<std::mutex> lock(state.mutex);
  if (state.worker_started) {
    return;
  }
  state.worker_started = true;
  state.stop_requested = false;
  state.worker = std::thread([] {
    auto& inner_state = GetLoggerState();
    std::unique_lock<std::mutex> lock(inner_state.mutex);
    while (true) {
      inner_state.cv.wait(lock, [&] {
        return !inner_state.queue.empty() || inner_state.stop_requested;
      });
      while (!inner_state.queue.empty()) {
        auto record = std::move(inner_state.queue.front());
        inner_state.queue.pop_front();
        lock.unlock();
        std::fprintf(stderr, "[%s] %-5s %s\n", FormatTimestamp().c_str(),
                     LevelToString(record.first), record.second.c_str());
        std::fflush(stderr);
        lock.lock();
      }
      if (inner_state.stop_requested) {
        break;
      }
    }
  });
}

void Logger::SetLevel(LogLevel level) {
  g_level.store(level, std::memory_order_relaxed);
}

LogLevel Logger::GetLevel() {
  return g_level.load(std::memory_order_relaxed);
}

void Logger::Log(LogLevel level, const char* fmt, ...) {
  if (!Enabled(level)) {
    return;
  }
  std::va_list args;
  va_start(args, fmt);
  Logv(level, fmt, args);
  va_end(args);
}

void Logger::Logv(LogLevel level, const char* fmt, std::va_list args) {
  if (!Enabled(level)) {
    return;
  }
  constexpr std::size_t kStackBufferSize = 1024;
  std::array<char, kStackBufferSize> buffer{};
  std::va_list args_copy;
  va_copy(args_copy, args);
  int written = std::vsnprintf(buffer.data(), buffer.size(), fmt, args_copy);
  va_end(args_copy);

  std::string message;
  if (written < 0) {
    message = "Log formatting error";
  } else if (static_cast<std::size_t>(written) >= buffer.size()) {
    message.resize(static_cast<std::size_t>(written) + 1);
    std::vsnprintf(message.data(), message.size(), fmt, args);
  } else {
    message.assign(buffer.data(), static_cast<std::size_t>(written));
  }

  Emit(level, message.c_str());
}

void Logger::Emit(LogLevel level, const char* message) {
  Logger::Initialize(GetLevel());
  auto& state = GetLoggerState();
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.queue.emplace_back(level, message);
  }
  state.cv.notify_one();
  if (level == LogLevel::kFatal) {
    Flush();
    Shutdown();
    std::abort();
  }
}

void Logger::Flush() {
  auto& state = GetLoggerState();
  if (!state.worker_started) {
    std::fflush(stderr);
    return;
  }
  std::unique_lock<std::mutex> lock(state.mutex);
  state.cv.wait(lock, [&] { return state.queue.empty(); });
  std::fflush(stderr);
}

void Logger::Shutdown() {
  auto& state = GetLoggerState();
  std::unique_lock<std::mutex> lock(state.mutex);
  if (!state.worker_started) {
    return;
  }
  state.stop_requested = true;
  state.cv.notify_all();
  lock.unlock();
  if (state.worker.joinable()) {
    state.worker.join();
  }
  lock.lock();
  state.worker_started = false;
  state.stop_requested = false;
  state.queue.clear();
}

}  // namespace util
