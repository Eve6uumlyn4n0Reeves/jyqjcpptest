#include "file/file_loader.h"

#include <cstddef>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <filesystem>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unordered_map>
#include <unistd.h>
#include <utility>

#include "http/mime.h"
#include "util/logger.h"

namespace file {

DocResult::DocResult(DocResult&& other) noexcept
    : type(other.type),
      content(std::move(other.content)),
      mime_type(std::move(other.mime_type)),
      file_fd(other.file_fd),
      file_size(other.file_size) {
  other.type = Type::kNone;
  other.file_fd = -1;
  other.file_size = 0;
}

DocResult& DocResult::operator=(DocResult&& other) noexcept {
  if (this == &other) {
    return *this;
  }
  if (type == Type::kFile && file_fd >= 0) {
    ::close(file_fd);
  }
  type = other.type;
  content = std::move(other.content);
  mime_type = std::move(other.mime_type);
  file_fd = other.file_fd;
  file_size = other.file_size;
  other.type = Type::kNone;
  other.file_fd = -1;
  other.file_size = 0;
  return *this;
}

DocResult::~DocResult() {
  if (type == Type::kFile && file_fd >= 0) {
    ::close(file_fd);
  }
}

namespace {

bool ContainsDotDot(std::string_view path) {
  return path.find("..") != std::string_view::npos;
}

constexpr std::size_t kMaxCacheBytes = 256 * 1024;

struct CacheEntry {
  std::string content;
  std::string mime;
  std::filesystem::file_time_type mtime{};
};

std::mutex g_cache_mutex;
std::unordered_map<std::string, CacheEntry> g_cache;

}  // namespace

bool IsSafePath(std::string_view path) {
  if (path.empty()) {
    return false;
  }
  if (path.front() == '/') {
    return false;
  }
  if (ContainsDotDot(path)) {
    return false;
  }
  return true;
}

bool ReadFileToString(std::string_view path, std::string& output) {
  std::ifstream file(std::string(path), std::ios::in | std::ios::binary);
  if (!file) {
    LOG_WARN("Failed to open file '%s': %s", std::string(path).c_str(), std::strerror(errno));
    return false;
  }
  std::ostringstream ss;
  ss << file.rdbuf();
  output = ss.str();
  return true;
}

std::optional<std::string> ResolveDocPath(const std::string& doc_root, std::string_view request_path) {
  std::string relative;
  std::size_t start = 0;
  while (start < request_path.size() && request_path[start] == '/') {
    ++start;
  }
  relative.assign(request_path.substr(start));
  if (relative.empty()) {
    relative = "index.html";
  }
  if (!IsSafePath(relative)) {
    return std::nullopt;
  }
  std::string full = doc_root;
  if (full.empty()) {
    full = "./";
  }
  if (!full.empty() && full.back() != '/') {
    full.push_back('/');
  }
  full.append(relative);
  return full;
}

bool ReadFromDocRoot(const std::string& doc_root, std::string_view request_path, DocResult& result) {
  result = DocResult{};
  auto resolved = ResolveDocPath(doc_root, request_path);
  if (!resolved) {
    LOG_WARN("Rejected unsafe path '%.*s'", static_cast<int>(request_path.size()), request_path.data());
    return false;
  }
  const std::string& full_path = *resolved;

  std::error_code ec;
  auto mtime = std::filesystem::last_write_time(full_path, ec);
  if (!ec) {
    std::lock_guard<std::mutex> lock(g_cache_mutex);
    auto it = g_cache.find(full_path);
    if (it != g_cache.end() && it->second.mtime == mtime) {
      result.type = DocResult::Type::kInMemory;
      result.content = it->second.content;
      result.mime_type = it->second.mime;
      return true;
    }
  }

  std::string resolved_mime(http::MimeTypeFromPath(full_path));

  std::error_code size_ec;
  auto file_size = std::filesystem::file_size(full_path, size_ec);

  if (!size_ec && file_size > kMaxCacheBytes) {
    int fd = ::open(full_path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd == -1) {
      LOG_WARN("Failed to open file '%s': %s", full_path.c_str(), std::strerror(errno));
      return false;
    }
    result.type = DocResult::Type::kFile;
    result.file_fd = fd;
    result.file_size = static_cast<std::size_t>(file_size);
    result.mime_type = std::move(resolved_mime);
    return true;
  }

  std::string data;
  if (!ReadFileToString(full_path, data)) {
    return false;
  }

  if (!ec && data.size() <= kMaxCacheBytes) {
    std::lock_guard<std::mutex> lock(g_cache_mutex);
    CacheEntry& entry = g_cache[full_path];
    entry.content = std::move(data);
    entry.mime = resolved_mime;
    entry.mtime = mtime;
    result.type = DocResult::Type::kInMemory;
    result.content = entry.content;
    result.mime_type = entry.mime;
    return true;
  }

  result.type = DocResult::Type::kInMemory;
  result.content = std::move(data);
  result.mime_type = std::move(resolved_mime);
  return true;
}

}  // namespace file
