#include "server/connection.h"

#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#ifdef __linux__
#include <sys/sendfile.h>
#endif

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <exception>
#include <string_view>

#include "demo_pages/index_page.h"
#include "http/parser.h"
#include "metrics/metrics_registry.h"
#include "util/datetime.h"
#include "util/logger.h"

namespace server {
namespace {

constexpr std::size_t kReadBufferChunk = 4096;
constexpr std::size_t kReadBufferCompactThreshold = 4096;

std::string_view StatusMessage(int status) {
  switch (status) {
    case 400:
      return "Bad Request";
    case 404:
      return "Not Found";
    case 405:
      return "Method Not Allowed";
    case 413:
      return "Payload Too Large";
    case 500:
      return "Internal Server Error";
    default:
      return "Error";
  }
}

}  // namespace

Connection::Connection(const AppConfig& config, const http::Router& router)
    : fd_(-1), config_(config), router_(router) {}

Connection::~Connection() {
  if (!closed_ && fd_ >= 0) {
    ::close(fd_);
  }
  if (file_body_fd_ != -1) {
    ::close(file_body_fd_);
    file_body_fd_ = -1;
  }
}

bool Connection::HandleReadable() {
  if (closed_) {
    return false;
  }

  if (read_offset_ > 0) {
    if (read_offset_ == read_buffer_.size()) {
      read_buffer_.clear();
      read_offset_ = 0;
    } else if (read_offset_ >= kReadBufferCompactThreshold) {
      read_buffer_.erase(0, read_offset_);
      read_offset_ = 0;
    }
  }

  char buffer[kReadBufferChunk];
  while (true) {
    ssize_t n = ::recv(fd_, buffer, sizeof(buffer), 0);
    if (n > 0) {
      read_buffer_.append(buffer, static_cast<std::size_t>(n));
      const std::size_t pending = read_buffer_.size() - read_offset_;
      if (pending > config_.max_header_bytes) {
        PrepareErrorResponse(413, StatusMessage(413));
        metrics::MetricsRegistry::Instance().IncrementErrors();
        break;
      }
      continue;
    }
    if (n == 0) {
      Close();
      return false;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      break;
    }
    LOG_DEBUG("recv error on fd %d: %s", fd_, std::strerror(errno));
    metrics::MetricsRegistry::Instance().IncrementErrors();
    Close();
    return false;
  }

  return closed_ ? false : TryProcessRequestBuffer();
}

bool Connection::HandleWritable() {
  if (closed_) {
    return false;
  }

  while (wants_write()) {
    iovec iov[2];
    int iovcnt = 0;
    if (write_header_offset_ < write_header_.size()) {
      iov[iovcnt].iov_base = write_header_.data() + write_header_offset_;
      iov[iovcnt].iov_len = write_header_.size() - write_header_offset_;
      ++iovcnt;
    }
    if (send_body_ && write_body_offset_ < write_body_.size()) {
      iov[iovcnt].iov_base = write_body_.data() + write_body_offset_;
      iov[iovcnt].iov_len = write_body_.size() - write_body_offset_;
      ++iovcnt;
    }

    ssize_t n = ::writev(fd_, iov, iovcnt);
    if (n > 0) {
      std::size_t remaining = static_cast<std::size_t>(n);
      if (write_header_offset_ < write_header_.size()) {
        std::size_t header_remaining = write_header_.size() - write_header_offset_;
        std::size_t consumed = std::min(header_remaining, remaining);
        write_header_offset_ += consumed;
        remaining -= consumed;
      }
      if (remaining > 0 && send_body_ && write_body_offset_ < write_body_.size()) {
        std::size_t body_remaining = write_body_.size() - write_body_offset_;
        std::size_t consumed = std::min(body_remaining, remaining);
        write_body_offset_ += consumed;
        remaining -= consumed;
      }
      continue;
    }
    if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      return true;
    }
    if (n == -1 && errno == EINTR) {
      continue;
    }
    LOG_DEBUG("send error on fd %d: %s", fd_, std::strerror(errno));
    metrics::MetricsRegistry::Instance().IncrementErrors();
    Close();
    return false;
  }

  while (file_body_fd_ != -1 && file_body_remaining_ > 0) {
#ifdef __linux__
    ssize_t sent = ::sendfile(fd_, file_body_fd_, &file_body_offset_, file_body_remaining_);
    if (sent > 0) {
      file_body_remaining_ -= static_cast<std::size_t>(sent);
      continue;
    }
    if (sent == 0) {
      break;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      return true;
    }
    if (errno == EINTR) {
      continue;
    }
#else
    constexpr std::size_t kChunk = 64 * 1024;
    char buffer[kChunk];
    ssize_t read_bytes = ::pread(file_body_fd_, buffer, std::min(kChunk, file_body_remaining_),
                                 file_body_offset_);
    if (read_bytes > 0) {
      ssize_t written_total = 0;
      while (written_total < read_bytes) {
        ssize_t wrote = ::write(fd_, buffer + written_total, read_bytes - written_total);
        if (wrote > 0) {
          written_total += wrote;
          continue;
        }
        if (wrote == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
          file_body_offset_ += written_total;
          file_body_remaining_ -= static_cast<std::size_t>(written_total);
          return true;
        }
        if (wrote == -1 && errno == EINTR) {
          continue;
        }
        LOG_DEBUG("send error on fd %d: %s", fd_, std::strerror(errno));
        metrics::MetricsRegistry::Instance().IncrementErrors();
        Close();
        return false;
      }
      file_body_offset_ += read_bytes;
      file_body_remaining_ -= static_cast<std::size_t>(read_bytes);
      continue;
    }
    if (read_bytes == 0) {
      break;
    }
    if (read_bytes == -1 && errno == EINTR) {
      continue;
    }
    if (read_bytes == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      return true;
    }
#endif
    LOG_DEBUG("sendfile error on fd %d: %s", fd_, std::strerror(errno));
    metrics::MetricsRegistry::Instance().IncrementErrors();
    Close();
    return false;
  }

  if (file_body_fd_ != -1 && file_body_remaining_ == 0) {
    ::close(file_body_fd_);
    file_body_fd_ = -1;
    file_body_offset_ = 0;
  }

  if (keep_alive_) {
    ResetForNextRequest();
    return TryProcessRequestBuffer();
  }

  Close();
  return false;
}

void Connection::PrepareResponse(const http::Request& request) {
  http::Response response;
  response.SetConnectionClose(request.connection_close);
  response.SetHeader("Date", util::HttpDateString());

  bool handled = router_.Route(request, response);
  if (!handled) {
    response.SetStatus(404, StatusMessage(404));
    response.SetContentType("text/html; charset=utf-8");
    response.SetBody(demo_pages::kNotFoundHtml);
  }

  metrics::MetricsRegistry::Instance().IncrementStatus(response.status_code());
  keep_alive_ = !response.connection_close();
  const bool send_body = (request.method != http::Method::kHead);
  response.SerializeTo(send_body, write_header_, write_body_);
  send_body_ = send_body;
  auto* file_body = response.file_body();
  if (file_body && send_body) {
    file_body_fd_ = response.DetachFileBodyFd();
    file_body_remaining_ = file_body->size;
    file_body_offset_ = 0;
  } else if (file_body) {
    int fd = response.DetachFileBodyFd();
    if (fd >= 0) {
      ::close(fd);
    }
  }
  write_header_offset_ = 0;
  write_body_offset_ = 0;
  response_prepared_ = true;
}

void Connection::PrepareErrorResponse(int status, std::string_view message) {
  http::Response response;
  response.SetStatus(status, StatusMessage(status));
  response.SetConnectionClose(true);
  response.SetContentType("text/plain; charset=utf-8");
  response.SetBody(message);
  response.SetHeader("Date", util::HttpDateString());

  keep_alive_ = false;
  metrics::MetricsRegistry::Instance().IncrementStatus(status);
  response.SerializeTo(true, write_header_, write_body_);
  send_body_ = true;
  write_header_offset_ = 0;
  write_body_offset_ = 0;
  response_prepared_ = true;
}

void Connection::ResetForNextRequest() {
  response_prepared_ = false;
  keep_alive_ = false;
  write_header_.clear();
  write_body_.clear();
  write_header_offset_ = 0;
  write_body_offset_ = 0;
  send_body_ = true;
  if (file_body_fd_ != -1) {
    ::close(file_body_fd_);
    file_body_fd_ = -1;
  }
  file_body_remaining_ = 0;
  file_body_offset_ = 0;
  current_request_.Clear();
}

void Connection::Close() {
  if (closed_) {
    return;
  }
  closed_ = true;
  ::close(fd_);
  fd_ = -1;
  if (file_body_fd_ != -1) {
    ::close(file_body_fd_);
    file_body_fd_ = -1;
  }
}

bool Connection::TryProcessRequestBuffer() {
  if (response_prepared_ || closed_) {
    return !closed_;
  }

  std::string_view available(read_buffer_.data() + read_offset_, read_buffer_.size() - read_offset_);
  auto header_end = available.find("\r\n\r\n");
  if (header_end == std::string::npos) {
    if (read_offset_ > 0 && read_offset_ >= kReadBufferCompactThreshold &&
        read_offset_ > read_buffer_.size() / 2) {
      read_buffer_.erase(0, read_offset_);
      read_offset_ = 0;
    }
    return true;
  }

  std::string_view head(available.data(), header_end + 4);
  std::string error;
  if (!http::ParseHttpRequest(head, current_request_, error)) {
    PrepareErrorResponse(400, error.empty() ? StatusMessage(400) : error);
    metrics::MetricsRegistry::Instance().IncrementErrors();
    read_buffer_.clear();
    read_offset_ = 0;
    return !closed_;
  }

  if (current_request_.method == http::Method::kUnsupported) {
    PrepareErrorResponse(405, StatusMessage(405));
    metrics::MetricsRegistry::Instance().IncrementErrors();
    read_buffer_.clear();
    read_offset_ = 0;
    return !closed_;
  }

  read_offset_ += header_end + 4;
  if (read_offset_ >= read_buffer_.size()) {
    read_buffer_.clear();
    read_offset_ = 0;
  }

  metrics::MetricsRegistry::Instance().IncrementRequests();
  try {
    PrepareResponse(current_request_);
  } catch (const std::exception& ex) {
    LOG_ERROR("Connection %d handler threw exception: %s", fd_, ex.what());
    PrepareErrorResponse(500, StatusMessage(500));
    metrics::MetricsRegistry::Instance().IncrementErrors();
    read_buffer_.clear();
    read_offset_ = 0;
  }

  return !closed_;
}

void Connection::Initialize(int fd) {
  fd_ = fd;
  closed_ = false;
  response_prepared_ = false;
  keep_alive_ = false;
  read_buffer_.clear();
  read_offset_ = 0;
  write_header_.clear();
  write_body_.clear();
  write_header_offset_ = 0;
  write_body_offset_ = 0;
  send_body_ = true;
  if (file_body_fd_ != -1) {
    ::close(file_body_fd_);
    file_body_fd_ = -1;
  }
  file_body_remaining_ = 0;
  file_body_offset_ = 0;
  current_request_.Clear();
}

void Connection::Recycle() {
  if (!closed_ && fd_ >= 0) {
    ::close(fd_);
  }
  closed_ = true;
  fd_ = -1;
  response_prepared_ = false;
  keep_alive_ = false;
  read_buffer_.clear();
  read_offset_ = 0;
  write_header_.clear();
  write_body_.clear();
  write_header_offset_ = 0;
  write_body_offset_ = 0;
  send_body_ = true;
  if (file_body_fd_ != -1) {
    ::close(file_body_fd_);
    file_body_fd_ = -1;
  }
  file_body_remaining_ = 0;
  file_body_offset_ = 0;
  current_request_.Clear();
}

}  // namespace server
