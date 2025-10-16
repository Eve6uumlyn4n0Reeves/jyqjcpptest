#include "http/response.h"

#include <array>
#include <charconv>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <unistd.h>

namespace http {

namespace {

constexpr const char* kDefaultReasonOK = "OK";
constexpr const char* kDefaultReasonBadRequest = "Bad Request";
constexpr const char* kDefaultReasonNotFound = "Not Found";
constexpr const char* kDefaultReasonMethodNotAllowed = "Method Not Allowed";
constexpr const char* kDefaultReasonPayloadTooLarge = "Payload Too Large";
constexpr const char* kDefaultReasonInternalServerError = "Internal Server Error";

const char* DefaultReasonPhrase(int status_code) {
  switch (status_code) {
    case 200:
      return kDefaultReasonOK;
    case 400:
      return kDefaultReasonBadRequest;
    case 404:
      return kDefaultReasonNotFound;
    case 405:
      return kDefaultReasonMethodNotAllowed;
    case 413:
      return kDefaultReasonPayloadTooLarge;
    case 500:
      return kDefaultReasonInternalServerError;
    default:
      return "OK";
  }
}

const std::string& CachedStatusLine(int status_code, const std::string& reason) {
  static std::mutex mutex;
  static std::unordered_map<std::string, std::string> cache;
  std::string key = std::to_string(status_code) + "|" + reason;
  std::lock_guard<std::mutex> lock(mutex);
  auto it = cache.find(key);
  if (it != cache.end()) {
    return it->second;
  }
  std::string value = "HTTP/1.1 " + std::to_string(status_code) + ' ' + reason + "\r\n";
  auto [inserted_it, _] = cache.emplace(std::move(key), std::move(value));
  return inserted_it->second;
}

}  // namespace

Response::Response() : status_code_(200), reason_(DefaultReasonPhrase(200)) {}

Response::~Response() {
  if (body_kind_ == BodyKind::kFile && file_body_.fd >= 0) {
    ::close(file_body_.fd);
    file_body_.fd = -1;
  }
}

void Response::SetStatus(int status_code, std::string_view reason) {
  status_code_ = status_code;
  if (reason.empty()) {
    reason_ = DefaultReasonPhrase(status_code);
  } else {
    reason_.assign(reason);
  }
}

void Response::SetContentType(std::string_view content_type) {
  SetHeader("Content-Type", content_type);
}

void Response::SetHeader(std::string_view name, std::string_view value) {
  headers_[std::string(name)] = std::string(value);
}

void Response::SetConnectionClose(bool close) {
  connection_close_ = close;
  SetHeader("Connection", close ? "close" : "keep-alive");
}

void Response::SetBody(std::string body) {
  body_ = std::move(body);
  body_kind_ = BodyKind::kString;
  if (file_body_.fd >= 0) {
    ::close(file_body_.fd);
    file_body_.fd = -1;
  }
  file_body_.size = 0;
}

void Response::SetBody(std::string_view body) {
  body_.assign(body.data(), body.size());
  body_kind_ = BodyKind::kString;
  if (file_body_.fd >= 0) {
    ::close(file_body_.fd);
    file_body_.fd = -1;
  }
  file_body_.size = 0;
}

void Response::SetFileBody(int fd, std::size_t size) {
  if (body_kind_ == BodyKind::kFile && file_body_.fd >= 0) {
    ::close(file_body_.fd);
  }
  body_kind_ = BodyKind::kFile;
  file_body_.fd = fd;
  file_body_.size = size;
  body_.clear();
}

const Response::FileBody* Response::file_body() const {
  if (body_kind_ != BodyKind::kFile || file_body_.fd < 0) {
    return nullptr;
  }
  return &file_body_;
}

int Response::DetachFileBodyFd() {
  if (body_kind_ != BodyKind::kFile) {
    return -1;
  }
  int fd = file_body_.fd;
  file_body_.fd = -1;
  return fd;
}

void Response::SerializeTo(bool send_body, std::string& header_out, std::string& body_out) const {
  header_out.clear();
  header_out.reserve(128 + reason_.size() + headers_.size() * 32);
  header_out.append(CachedStatusLine(status_code_, reason_));

  bool has_content_length = false;
  bool has_connection = false;
  bool has_server = false;
  for (const auto& kv : headers_) {
    if (!has_content_length && kv.first == "Content-Length") {
      has_content_length = true;
    }
    if (!has_connection && kv.first == "Connection") {
      has_connection = true;
    }
    if (!has_server && kv.first == "Server") {
      has_server = true;
    }
    header_out.append(kv.first);
    header_out.append(": ");
    header_out.append(kv.second);
    header_out.append("\r\n");
  }

  if (!has_content_length) {
    header_out.append("Content-Length: ");
    std::array<char, 32> length_buf{};
    auto len_result = std::to_chars(length_buf.data(), length_buf.data() + length_buf.size(),
                                    static_cast<unsigned long long>(body_size()));
    if (len_result.ec == std::errc()) {
      header_out.append(length_buf.data(), len_result.ptr);
    } else {
      header_out.append("0");
    }
    header_out.append("\r\n");
  }
  if (!has_connection) {
    header_out.append("Connection: ");
    header_out.append(connection_close_ ? "close" : "keep-alive");
    header_out.append("\r\n");
  }
  if (!has_server) {
    header_out.append("Server: cxx-http-server/0.1\r\n");
  }

  header_out.append("\r\n");
  if (send_body) {
    if (body_kind_ == BodyKind::kString) {
      body_out = body_;
    } else {
      body_out.clear();
    }
  } else {
    body_out.clear();
  }
}

std::string Response::Serialize(bool send_body) const {
  std::string header;
  std::string body;
  SerializeTo(send_body, header, body);
  if (send_body && !body.empty()) {
    header.append(body);
  }
  return header;
}

}  // namespace http
