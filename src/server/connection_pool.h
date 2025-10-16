#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include "server/connection.h"

namespace server {

class ConnectionPool {
 public:
  ConnectionPool(std::size_t capacity, const AppConfig& config, const http::Router& router);

  Connection* Acquire(int fd);
  void Release(Connection* conn);

  std::size_t capacity() const { return storage_.size(); }
  std::size_t available() const { return free_list_.size(); }

 private:
  std::vector<std::unique_ptr<Connection>> storage_;
  std::vector<Connection*> free_list_;
};

}  // namespace server
