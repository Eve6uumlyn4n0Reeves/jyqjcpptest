#include "http/mime.h"

#include <array>
#include <algorithm>
#include <cctype>

namespace http {

namespace {

struct ExtensionMime {
  std::string_view ext;
  std::string_view mime;
};

constexpr std::array<ExtensionMime, 12> kMimeTable{{
    {"html", "text/html; charset=utf-8"},
    {"htm", "text/html; charset=utf-8"},
    {"css", "text/css"},
    {"js", "application/javascript"},
    {"json", "application/json"},
    {"txt", "text/plain; charset=utf-8"},
    {"png", "image/png"},
    {"jpg", "image/jpeg"},
    {"jpeg", "image/jpeg"},
    {"gif", "image/gif"},
    {"svg", "image/svg+xml"},
    {"ico", "image/x-icon"},
}};

std::string_view DefaultMime() {
  static constexpr std::string_view kDefault = "application/octet-stream";
  return kDefault;
}

std::string_view LookupMime(std::string_view ext) {
  for (const auto& entry : kMimeTable) {
    if (entry.ext == ext) {
      return entry.mime;
    }
  }
  return DefaultMime();
}

std::string_view GetExtension(std::string_view path) {
  auto slash = path.find_last_of('/');
  if (slash != std::string_view::npos) {
    path.remove_prefix(slash + 1);
  }
  auto dot = path.find_last_of('.');
  if (dot == std::string_view::npos || dot + 1 >= path.size()) {
    return std::string_view{};
  }
  return path.substr(dot + 1);
}

}  // namespace

std::string_view MimeTypeFromPath(std::string_view path) {
  auto ext = GetExtension(path);
  if (ext.empty()) {
    return DefaultMime();
  }
  std::string lower(ext);
  std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return LookupMime(lower);
}

}  // namespace http
