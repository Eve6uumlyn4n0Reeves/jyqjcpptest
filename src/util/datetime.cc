#include "util/datetime.h"

#include <chrono>
#include <ctime>
#include <mutex>
#include <string>

namespace util {

namespace {

constexpr int kBufferSize = 128;

std::string Format(time_t t) {
  char buffer[kBufferSize];
  tm tm_value;
  gmtime_r(&t, &tm_value);
  std::strftime(buffer, sizeof(buffer), "%a, %d %b %Y %H:%M:%S GMT", &tm_value);
  return std::string(buffer);
}

}  // namespace

const std::string& HttpDateString() {
  static std::mutex mutex;
  static time_t last_time = -1;
  static std::string cached;

  auto now = std::chrono::system_clock::now();
  time_t current = std::chrono::system_clock::to_time_t(now);
  if (current == last_time && !cached.empty()) {
    return cached;
  }
  std::lock_guard<std::mutex> lock(mutex);
  if (current != last_time || cached.empty()) {
    cached = Format(current);
    last_time = current;
  }
  return cached;
}

}  // namespace util
