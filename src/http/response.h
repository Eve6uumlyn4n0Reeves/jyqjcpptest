#pragma once

#include <string>
#include <string_view>
#include <unordered_map>

namespace http {

class Response {
 public:
 Response();
  ~Response();

  void SetStatus(int status_code, std::string_view reason);
  void SetContentType(std::string_view content_type);
  void SetHeader(std::string_view name, std::string_view value);
  void SetConnectionClose(bool close);
  void SetBody(std::string body);
  void SetBody(std::string_view body);
  void SetFileBody(int fd, std::size_t size);

  struct FileBody {
    int fd = -1;
    std::size_t size = 0;
  };

  const FileBody* file_body() const;
  int DetachFileBodyFd();

  int status_code() const { return status_code_; }
  bool connection_close() const { return connection_close_; }
  std::size_t body_size() const {
    return body_kind_ == BodyKind::kFile ? file_body_.size : body_.size();
  }

  // Serializes the response into a single buffer. The `send_body` flag controls whether
  // the body bytes are appended (e.g., to support HEAD responses while keeping Content-Length).
  std::string Serialize(bool send_body) const;
  void SerializeTo(bool send_body, std::string& header_out, std::string& body_out) const;

 private:
  int status_code_;
  std::string reason_;
  bool connection_close_ = false;
  std::unordered_map<std::string, std::string> headers_;
  std::string body_;
  enum class BodyKind { kNone, kString, kFile };
  BodyKind body_kind_ = BodyKind::kNone;
  FileBody file_body_{};
};

}  // namespace http
