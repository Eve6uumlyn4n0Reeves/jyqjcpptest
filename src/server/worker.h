#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <unordered_map>

#include "server/app_config.h"
#include "server/connection.h"
#include "server/connection_pool.h"
#include "server/timers.h"

struct epoll_event;

namespace server {

class Worker {
 public:
  Worker(int id, const AppConfig& config, const http::Router& router, std::size_t connection_limit,
         int shared_listen_fd = -1);
  ~Worker();

  Worker(const Worker&) = delete;
  Worker& operator=(const Worker&) = delete;

  bool Start();
  void Stop();
  void Join();

 private:
  void Run();
  void Cleanup();
  void AcceptConnections();
  void HandleConnectionEvent(Connection* conn, std::uint32_t events);
  void UpdateConnectionEvents(Connection* conn);
  void CloseConnection(Connection* conn);
  void CloseAllConnections();
  void DrainWakeFd();
  void UpdateTimerFd();
  void HandleTimerEvents();
  void ArmReadTimeout(Connection* conn);
  void ArmIdleTimeout(Connection* conn);
  std::uint64_t NowNs() const;

  static std::uint64_t EncodeConnection(Connection* conn) {
    return reinterpret_cast<std::uint64_t>(conn);
  }

  static Connection* DecodeConnection(std::uint64_t token) {
    return reinterpret_cast<Connection*>(token);
  }

  static constexpr std::uint64_t kListenerToken = 0x1;
  static constexpr std::uint64_t kWakeToken = 0x2;
  static constexpr std::uint64_t kTimerToken = 0x3;

  int id_;
  AppConfig config_;
  const http::Router& router_;
  const std::size_t connection_limit_;
  std::thread thread_;
  int listen_fd_ = -1;
  int shared_listen_fd_ = -1;
  int epoll_fd_ = -1;
  int wake_fd_ = -1;
  int timer_fd_ = -1;
  std::atomic<bool> stop_requested_{false};
  bool started_ = false;

  ConnectionPool connection_pool_;
  std::unordered_map<int, Connection*> connections_;
  std::unordered_map<int, std::uint64_t> read_timer_ids_;
  std::unordered_map<int, std::uint64_t> idle_timer_ids_;
  TimerWheel timer_wheel_;
};

}  // namespace server
