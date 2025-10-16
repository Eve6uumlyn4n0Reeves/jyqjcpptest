#pragma once

#include <string>
#include <string_view>

#include "http/request.h"
#include "http/response.h"
#include "http/router.h"
#include "server/app_config.h"

namespace server {

class Connection {
 public:
  Connection(const AppConfig& config, const http::Router& router);
  ~Connection();

  Connection(const Connection&) = delete;
  Connection& operator=(const Connection&) = delete;

  int fd() const { return fd_; }
  bool closed() const { return closed_; }
  bool wants_write() const {
    return write_header_offset_ < write_header_.size() ||
           (send_body_ && write_body_offset_ < write_body_.size()) ||
           (file_body_fd_ != -1 && file_body_remaining_ > 0);
  }

  // Returns true if the connection remains open after handling readable data.
  bool HandleReadable();

  // Returns true if the connection remains open after attempting to flush pending data.
  bool HandleWritable();

  void Close();
  void Initialize(int fd);
  void Recycle();

 private:
  void PrepareResponse(const http::Request& request);
  void PrepareErrorResponse(int status, std::string_view message);
  void ResetForNextRequest();
  bool TryProcessRequestBuffer();

  int fd_;
  const AppConfig& config_;
  const http::Router& router_;
  bool closed_ = false;
  bool response_prepared_ = false;
  bool keep_alive_ = false;
  http::Request current_request_;
  std::string read_buffer_;
  std::size_t read_offset_ = 0;
  std::string write_header_;
  std::string write_body_;
  std::size_t write_header_offset_ = 0;
  std::size_t write_body_offset_ = 0;
  bool send_body_ = true;
  int file_body_fd_ = -1;
  std::size_t file_body_remaining_ = 0;
  off_t file_body_offset_ = 0;
};

}  // namespace server
