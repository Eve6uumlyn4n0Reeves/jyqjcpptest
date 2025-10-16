#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include "util/logger.h"

namespace server {

struct AppConfig {
  int port = 8080;
  std::size_t workers = 0;  // 0 => detect automatically
  std::string doc_root = "./public";
  std::size_t max_connections = 100'000;
  std::size_t max_header_bytes = 8192;
  int keepalive_timeout_seconds = 30;
  int read_timeout_seconds = 5;
  int write_timeout_seconds = 5;
  bool reuse_port = true;
  bool metrics_enabled = true;
  util::LogLevel log_level = util::LogLevel::kInfo;
  std::optional<std::string> config_path;
};

struct AppConfigParseResult {
  AppConfig config;
  bool show_help = false;
  std::optional<std::string> error;
};

AppConfigParseResult ParseAppConfig(int argc, char* argv[]);
void PrintAppConfigUsage(const char* program_name);

}  // namespace server
