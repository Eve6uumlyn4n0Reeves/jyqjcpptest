#include "server/connection_pool.h"

#include <algorithm>

namespace server {

ConnectionPool::ConnectionPool(std::size_t capacity, const AppConfig& config, const http::Router& router) {
  storage_.reserve(capacity);
  free_list_.reserve(capacity);
  for (std::size_t i = 0; i < capacity; ++i) {
    auto conn = std::make_unique<Connection>(config, router);
    free_list_.push_back(conn.get());
    storage_.push_back(std::move(conn));
  }
}

Connection* ConnectionPool::Acquire(int fd) {
  if (free_list_.empty()) {
    return nullptr;
  }
  Connection* conn = free_list_.back();
  free_list_.pop_back();
  conn->Initialize(fd);
  return conn;
}

void ConnectionPool::Release(Connection* conn) {
  if (conn == nullptr) {
    return;
  }
  conn->Recycle();
  free_list_.push_back(conn);
}

}  // namespace server
