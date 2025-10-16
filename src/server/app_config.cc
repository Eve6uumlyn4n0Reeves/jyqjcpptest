#include "server/app_config.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace server {
namespace {

using util::LogLevel;

std::string ToLower(std::string_view input) {
  std::string lowered(input);
  std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return lowered;
}

template <typename T>
bool ParseInteger(std::string_view text, T& value) {
  T parsed{};
  auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
    return false;
  }
  value = parsed;
  return true;
}

bool ParseBool(std::string_view text, bool& value) {
  auto lowered = ToLower(text);
  if (lowered == "1" || lowered == "true" || lowered == "yes" || lowered == "on") {
    value = true;
    return true;
  }
  if (lowered == "0" || lowered == "false" || lowered == "no" || lowered == "off") {
    value = false;
    return true;
  }
  return false;
}

std::optional<LogLevel> ParseLogLevelArg(std::string_view text) {
  bool ok = false;
  auto level = util::ParseLogLevel(text, ok);
  if (!ok) {
    return std::nullopt;
  }
  return level;
}

bool HandleKeyValue(const std::string_view key, const std::string_view value, AppConfig& config,
                    std::string& error) {
  if (key == "port") {
    int port = 0;
    if (!ParseInteger(value, port) || port <= 0 || port > 65535) {
      error = "Invalid port value";
      return false;
    }
    config.port = port;
    return true;
  }
  if (key == "workers") {
    std::size_t workers = 0;
    if (!ParseInteger(value, workers)) {
      error = "Invalid workers value";
      return false;
    }
    config.workers = workers;
    return true;
  }
  if (key == "docroot") {
    if (value.empty()) {
      error = "docroot cannot be empty";
      return false;
    }
    config.doc_root = std::string(value);
    return true;
  }
  if (key == "max-connections") {
    std::size_t max_conn = 0;
    if (!ParseInteger(value, max_conn) || max_conn == 0) {
      error = "Invalid max-connections value";
      return false;
    }
    config.max_connections = max_conn;
    return true;
  }
  if (key == "max-header-bytes") {
    std::size_t max_header = 0;
    if (!ParseInteger(value, max_header) || max_header < 1024) {
      error = "max-header-bytes must be >= 1024";
      return false;
    }
    config.max_header_bytes = max_header;
    return true;
  }
  if (key == "keepalive-timeout") {
    int timeout = 0;
    if (!ParseInteger(value, timeout) || timeout < 0) {
      error = "Invalid keepalive-timeout value";
      return false;
    }
    config.keepalive_timeout_seconds = timeout;
    return true;
  }
  if (key == "read-timeout") {
    int timeout = 0;
    if (!ParseInteger(value, timeout) || timeout < 0) {
      error = "Invalid read-timeout value";
      return false;
    }
    config.read_timeout_seconds = timeout;
    return true;
  }
  if (key == "write-timeout") {
    int timeout = 0;
    if (!ParseInteger(value, timeout) || timeout < 0) {
      error = "Invalid write-timeout value";
      return false;
    }
    config.write_timeout_seconds = timeout;
    return true;
  }
  if (key == "reuse-port") {
    bool reuse = true;
    if (!ParseBool(value, reuse)) {
      error = "Invalid reuse-port value";
      return false;
    }
    config.reuse_port = reuse;
    return true;
  }
  if (key == "metrics") {
    bool metrics = true;
    if (!ParseBool(value, metrics)) {
      error = "Invalid metrics value";
      return false;
    }
    config.metrics_enabled = metrics;
    return true;
  }
  if (key == "log-level") {
    auto level = ParseLogLevelArg(value);
    if (!level) {
      error = "Invalid log-level value";
      return false;
    }
    config.log_level = *level;
    return true;
  }
  if (key == "config") {
    config.config_path = std::string(value);
    return true;
  }

  error = "Unknown option '" + std::string(key) + "'";
  return false;
}

}  // namespace

AppConfigParseResult ParseAppConfig(int argc, char* argv[]) {
  AppConfigParseResult result;
  if (int detected = static_cast<int>(std::thread::hardware_concurrency()); detected > 0) {
    result.config.workers = static_cast<std::size_t>(detected);
  } else {
    result.config.workers = 4;
  }

  for (int i = 1; i < argc; ++i) {
    std::string_view arg(argv[i]);
    if (arg == "--help" || arg == "-h") {
      result.show_help = true;
      continue;
    }
    if (!arg.starts_with("--")) {
      result.error = "Expected option starting with '--', got '" + std::string(arg) + "'";
      return result;
    }
    arg.remove_prefix(2);
    auto equal_pos = arg.find('=');
    if (equal_pos == std::string_view::npos) {
      result.error = "Expected '--key=value' format for option '" + std::string(arg) + "'";
      return result;
    }
    auto key = arg.substr(0, equal_pos);
    auto value = arg.substr(equal_pos + 1);
    if (key.empty()) {
      result.error = "Option key cannot be empty";
      return result;
    }

    std::string error;
    if (!HandleKeyValue(ToLower(key), value, result.config, error)) {
      result.error = std::move(error);
      return result;
    }
  }

  if (result.config.workers == 0) {
    result.config.workers = 1;
  }

  return result;
}

void PrintAppConfigUsage(const char* program_name) {
  std::printf(
      "Usage: %s [options]\n\n"
      "Options:\n"
      "  --port=<int>                Listening port (default: 8080)\n"
      "  --workers=<int>             Worker threads (default: hardware concurrency)\n"
      "  --docroot=<path>            Document root for static files (default: ./public)\n"
      "  --max-connections=<int>     Maximum simultaneous connections (default: 100000)\n"
      "  --max-header-bytes=<int>    Maximum request header size (default: 8192)\n"
      "  --keepalive-timeout=<int>   Keep-alive idle timeout seconds (default: 30)\n"
      "  --read-timeout=<int>        Header read timeout seconds (default: 5)\n"
      "  --write-timeout=<int>       Write timeout seconds (default: 5)\n"
      "  --reuse-port=<bool>         Enable SO_REUSEPORT (default: true)\n"
      "  --metrics=<bool>            Enable metrics endpoint (default: true)\n"
      "  --log-level=<level>         Log level trace|debug|info|warn|error|fatal (default: info)\n"
      "  --config=<path>             Load configuration file (reserved for future use)\n"
      "  --help                      Show this help message\n",
      program_name);
}

}  // namespace server
