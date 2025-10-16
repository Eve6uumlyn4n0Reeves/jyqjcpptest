#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace file {

bool ReadFileToString(std::string_view path, std::string& output);
bool IsSafePath(std::string_view path);
std::optional<std::string> ResolveDocPath(const std::string& doc_root, std::string_view request_path);

struct DocResult {
  enum class Type {
    kNone,
    kInMemory,
    kFile,
  };

  Type type = Type::kNone;
  std::string content;
  std::string mime_type;
  int file_fd = -1;
  std::size_t file_size = 0;

  DocResult() = default;
  DocResult(const DocResult&) = delete;
  DocResult& operator=(const DocResult&) = delete;
  DocResult(DocResult&& other) noexcept;
  DocResult& operator=(DocResult&& other) noexcept;
  ~DocResult();
};

bool ReadFromDocRoot(const std::string& doc_root, std::string_view request_path, DocResult& result);

}  // namespace file
