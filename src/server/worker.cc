#include "server/worker.h"

#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <fcntl.h>
#include <netinet/tcp.h>
#include <array>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <utility>
#include <vector>

#include "metrics/metrics_registry.h"
#include "server/listener.h"
#include "server/timers.h"
#include "util/logger.h"

namespace server {

namespace {

constexpr int kMaxEpollEvents = 512;
constexpr std::uint64_t kNsPerSec = 1'000'000'000ULL;

}  // namespace

Worker::Worker(int id, const AppConfig& config, const http::Router& router, std::size_t connection_limit,
               int shared_listen_fd)
    : id_(id),
      config_(config),
      router_(router),
      connection_limit_(connection_limit),
      connection_pool_(connection_limit, config_, router_),
      shared_listen_fd_(shared_listen_fd) {}

Worker::~Worker() {
  Stop();
  Join();
  Cleanup();
}

bool Worker::Start() {
  if (started_) {
    return true;
  }
  if (shared_listen_fd_ >= 0) {
    listen_fd_ = fcntl(shared_listen_fd_, F_DUPFD_CLOEXEC, 0);
    if (listen_fd_ == -1) {
      LOG_ERROR("Worker %d failed to duplicate listening socket: %s", id_, std::strerror(errno));
      return false;
    }
    int flags = fcntl(listen_fd_, F_GETFL, 0);
    if (flags == -1) {
      LOG_ERROR("Worker %d failed to query duplicated socket flags: %s", id_, std::strerror(errno));
      Cleanup();
      return false;
    }
    if ((flags & O_NONBLOCK) == 0) {
      if (fcntl(listen_fd_, F_SETFL, flags | O_NONBLOCK) == -1) {
        LOG_ERROR("Worker %d failed to set non-blocking mode on duplicated socket: %s", id_,
                  std::strerror(errno));
        Cleanup();
        return false;
      }
    }
  } else {
    listen_fd_ = CreateListeningSocket(config_.port, config_.reuse_port);
    if (listen_fd_ == -1) {
      LOG_ERROR("Worker %d failed to create listening socket", id_);
      return false;
    }
  }

  epoll_fd_ = epoll_create1(EPOLL_CLOEXEC);
  if (epoll_fd_ == -1) {
    LOG_ERROR("Worker %d epoll_create1 failed: %s", id_, std::strerror(errno));
    Cleanup();
    return false;
  }

  wake_fd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
  if (wake_fd_ == -1) {
    LOG_ERROR("Worker %d eventfd failed: %s", id_, std::strerror(errno));
    Cleanup();
    return false;
  }

  timer_fd_ = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
  if (timer_fd_ == -1) {
    LOG_ERROR("Worker %d timerfd_create failed: %s", id_, std::strerror(errno));
    Cleanup();
    return false;
  }

  epoll_event listen_event{};
  listen_event.events = EPOLLIN | EPOLLET;
  listen_event.data.u64 = kListenerToken;
  if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, listen_fd_, &listen_event) == -1) {
    LOG_ERROR("Worker %d epoll_ctl ADD listen_fd failed: %s", id_, std::strerror(errno));
    Cleanup();
    return false;
  }

  epoll_event wake_event{};
  wake_event.events = EPOLLIN | EPOLLET;
  wake_event.data.u64 = kWakeToken;
  if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, wake_fd_, &wake_event) == -1) {
    LOG_ERROR("Worker %d epoll_ctl ADD wake_fd failed: %s", id_, std::strerror(errno));
    Cleanup();
    return false;
  }

  epoll_event timer_event{};
  timer_event.events = EPOLLIN | EPOLLET;
  timer_event.data.u64 = kTimerToken;
  if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, timer_fd_, &timer_event) == -1) {
    LOG_ERROR("Worker %d epoll_ctl ADD timer_fd failed: %s", id_, std::strerror(errno));
    Cleanup();
    return false;
  }

  try {
    thread_ = std::thread(&Worker::Run, this);
  } catch (const std::exception& ex) {
    LOG_ERROR("Worker %d failed to start thread: %s", id_, ex.what());
    Cleanup();
    return false;
  }
  started_ = true;
  LOG_INFO("Worker %d started", id_);
  return true;
}

void Worker::Stop() {
  if (!started_) {
    return;
  }
  bool expected = false;
  if (stop_requested_.compare_exchange_strong(expected, true)) {
    if (wake_fd_ != -1) {
      std::uint64_t val = 1;
      if (::write(wake_fd_, &val, sizeof(val)) == -1) {
        if (errno != EAGAIN) {
          LOG_WARN("Worker %d failed to write wake event: %s", id_, std::strerror(errno));
        }
      }
    }
  }
}

void Worker::Join() {
  if (thread_.joinable()) {
    thread_.join();
  }
  started_ = false;
}

void Worker::Cleanup() {
  if (listen_fd_ != -1) {
    ::close(listen_fd_);
    listen_fd_ = -1;
  }
  if (epoll_fd_ != -1) {
    ::close(epoll_fd_);
    epoll_fd_ = -1;
  }
  if (wake_fd_ != -1) {
    ::close(wake_fd_);
    wake_fd_ = -1;
  }
  if (timer_fd_ != -1) {
    ::close(timer_fd_);
    timer_fd_ = -1;
  }
}

void Worker::Run() {
  std::array<epoll_event, kMaxEpollEvents> events;

  while (!stop_requested_.load(std::memory_order_relaxed)) {
    int ready = epoll_wait(epoll_fd_, events.data(),
                           static_cast<int>(events.size()), -1);
    if (ready == -1) {
      if (errno == EINTR) {
        continue;
      }
      LOG_ERROR("Worker %d epoll_wait failed: %s", id_, std::strerror(errno));
      break;
    }

    for (int i = 0; i < ready; ++i) {
      uint32_t ev = events[i].events;
      std::uint64_t token = events[i].data.u64;
      if (token == kListenerToken) {
        AcceptConnections();
      } else if (token == kWakeToken) {
        DrainWakeFd();
        stop_requested_.store(true, std::memory_order_relaxed);
      } else if (token == kTimerToken) {
        HandleTimerEvents();
      } else {
        auto* conn = DecodeConnection(token);
        if (conn == nullptr) {
          continue;
        }
        HandleConnectionEvent(conn, ev);
      }
    }
  }

  CloseAllConnections();
  LOG_INFO("Worker %d stopped", id_);
}

void Worker::AcceptConnections() {
  while (!stop_requested_.load(std::memory_order_relaxed)) {
    sockaddr_storage addr{};
    socklen_t addr_len = sizeof(addr);
    int client_fd =
        ::accept4(listen_fd_, reinterpret_cast<sockaddr*>(&addr), &addr_len,
                  SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (client_fd == -1) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        break;
      }
      if (errno == EINTR) {
        continue;
      }
      LOG_WARN("Worker %d accept4 failed: %s", id_, std::strerror(errno));
      if (errno == EMFILE || errno == ENFILE) {
        stop_requested_.store(true, std::memory_order_relaxed);
      }
      break;
    }

    if (connections_.size() >= connection_limit_) {
      LOG_WARN("Worker %d connection limit reached (%zu), rejecting client", id_, connection_limit_);
      ::close(client_fd);
      metrics::MetricsRegistry::Instance().IncrementErrors();
      continue;
    }

    int tcp_nodelay = 1;
    if (setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, &tcp_nodelay, sizeof(tcp_nodelay)) == -1) {
      LOG_DEBUG("Worker %d failed to set TCP_NODELAY: %s", id_, std::strerror(errno));
    }

    Connection* conn_ptr = connection_pool_.Acquire(client_fd);
    if (conn_ptr == nullptr) {
      LOG_WARN("Worker %d connection pool exhausted, rejecting client", id_);
      ::close(client_fd);
      metrics::MetricsRegistry::Instance().IncrementErrors();
      continue;
    }
    epoll_event event{};
    event.events = EPOLLIN | EPOLLET | EPOLLRDHUP | EPOLLERR | EPOLLHUP;
    event.data.u64 = EncodeConnection(conn_ptr);
    if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, client_fd, &event) == -1) {
      LOG_WARN("Worker %d epoll_ctl ADD client failed: %s", id_, std::strerror(errno));
      ::close(client_fd);
      connection_pool_.Release(conn_ptr);
      continue;
    }

    connections_.emplace(client_fd, conn_ptr);
    metrics::MetricsRegistry::Instance().IncrementActiveConnections();
    ArmReadTimeout(conn_ptr);
    ArmIdleTimeout(conn_ptr);
  }
}

void Worker::HandleConnectionEvent(Connection* conn, std::uint32_t events) {
  auto it = connections_.find(conn->fd());
  if (it == connections_.end()) {
    return;
  }

  bool still_open = true;

  if (events & (EPOLLERR | EPOLLHUP | EPOLLRDHUP)) {
    still_open = false;
  } else {
    if (events & EPOLLIN) {
      still_open = conn->HandleReadable();
    }
    if (still_open && conn->wants_write()) {
      still_open = conn->HandleWritable();
    } else if (still_open && (events & EPOLLOUT)) {
      still_open = conn->HandleWritable();
    }
  }

  if (!still_open || conn->closed()) {
    CloseConnection(conn);
    return;
  }

  UpdateConnectionEvents(conn);
  ArmReadTimeout(conn);
  ArmIdleTimeout(conn);
}

void Worker::UpdateConnectionEvents(Connection* conn) {
  epoll_event event{};
  event.data.u64 = EncodeConnection(conn);
  event.events = EPOLLET | EPOLLRDHUP | EPOLLERR | EPOLLHUP | EPOLLIN;
  if (conn->wants_write()) {
    event.events |= EPOLLOUT;
  }
  if (epoll_ctl(epoll_fd_, EPOLL_CTL_MOD, conn->fd(), &event) == -1) {
    LOG_WARN("Worker %d epoll_ctl MOD failed for fd %d: %s", id_, conn->fd(), std::strerror(errno));
    CloseConnection(conn);
  }
}

void Worker::CloseConnection(Connection* conn) {
  int fd = conn->fd();
  if (epoll_fd_ != -1) {
    epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, fd, nullptr);
  }
  auto read_it = read_timer_ids_.find(fd);
  if (read_it != read_timer_ids_.end()) {
    timer_wheel_.Cancel(read_it->second);
    read_timer_ids_.erase(read_it);
  }
  auto idle_it = idle_timer_ids_.find(fd);
  if (idle_it != idle_timer_ids_.end()) {
    timer_wheel_.Cancel(idle_it->second);
    idle_timer_ids_.erase(idle_it);
  }
  auto it = connections_.find(fd);
  if (it != connections_.end()) {
    it->second->Close();
    connection_pool_.Release(it->second);
    connections_.erase(it);
    metrics::MetricsRegistry::Instance().DecrementActiveConnections();
  }
  UpdateTimerFd();
}

void Worker::CloseAllConnections() {
  std::vector<int> fds;
  fds.reserve(connections_.size());
  for (const auto& kv : connections_) {
    fds.push_back(kv.first);
  }
  for (int fd : fds) {
    auto it = connections_.find(fd);
    if (it != connections_.end()) {
      CloseConnection(it->second);
    }
  }
}

void Worker::DrainWakeFd() {
  std::uint64_t value;
  while (true) {
    ssize_t n = ::read(wake_fd_, &value, sizeof(value));
    if (n == sizeof(value)) {
      continue;
    }
    if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      break;
    }
    if (n == -1 && errno == EINTR) {
      continue;
    }
    break;
  }
}

void Worker::UpdateTimerFd() {
  if (timer_fd_ == -1) {
    return;
  }
  itimerspec spec{};
  if (!timer_wheel_.Empty()) {
    std::uint64_t deadline = timer_wheel_.NextDeadline();
    spec.it_value.tv_sec = static_cast<time_t>(deadline / kNsPerSec);
    spec.it_value.tv_nsec = static_cast<long>(deadline % kNsPerSec);
  }
  if (timerfd_settime(timer_fd_, TFD_TIMER_ABSTIME, &spec, nullptr) == -1) {
    LOG_WARN("Worker %d timerfd_settime failed: %s", id_, std::strerror(errno));
  }
}

void Worker::HandleTimerEvents() {
  if (timer_fd_ == -1) {
    return;
  }
  std::uint64_t expirations;
  while (true) {
    ssize_t n = ::read(timer_fd_, &expirations, sizeof(expirations));
    if (n == sizeof(expirations)) {
      continue;
    }
    if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      break;
    }
    if (n == -1 && errno == EINTR) {
      continue;
    }
    break;
  }

  auto now = NowNs();
  TimerWheel::Entry entry;
  while (timer_wheel_.PopExpired(now, entry)) {
    int fd = entry.fd;
    auto conn_it = connections_.find(fd);
    if (conn_it == connections_.end()) {
      continue;
    }

    bool handled = false;
    auto read_it = read_timer_ids_.find(fd);
    if (read_it != read_timer_ids_.end() && read_it->second == entry.id) {
      read_timer_ids_.erase(read_it);
      handled = true;
      LOG_DEBUG("Worker %d closing fd %d due to read timeout", id_, fd);
    }

    auto idle_it = idle_timer_ids_.find(fd);
    if (idle_it != idle_timer_ids_.end() && idle_it->second == entry.id) {
      idle_timer_ids_.erase(idle_it);
      handled = true;
      LOG_DEBUG("Worker %d closing fd %d due to idle timeout", id_, fd);
    }

    if (!handled) {
      continue;
    }

    metrics::MetricsRegistry::Instance().IncrementErrors();
    CloseConnection(conn_it->second);
  }
  UpdateTimerFd();
}

void Worker::ArmReadTimeout(Connection* conn) {
  if (config_.read_timeout_seconds <= 0) {
    return;
  }
  int fd = conn->fd();
  auto now = NowNs();
  auto deadline = now + static_cast<std::uint64_t>(config_.read_timeout_seconds) * kNsPerSec;
  auto it = read_timer_ids_.find(fd);
  if (it != read_timer_ids_.end()) {
    timer_wheel_.Cancel(it->second);
  }
  auto id = timer_wheel_.Add(fd, deadline);
  read_timer_ids_[fd] = id;
  UpdateTimerFd();
}

void Worker::ArmIdleTimeout(Connection* conn) {
  if (config_.keepalive_timeout_seconds <= 0) {
    return;
  }
  int fd = conn->fd();
  auto now = NowNs();
  auto deadline = now + static_cast<std::uint64_t>(config_.keepalive_timeout_seconds) * kNsPerSec;
  auto it = idle_timer_ids_.find(fd);
  if (it != idle_timer_ids_.end()) {
    timer_wheel_.Cancel(it->second);
  }
  auto id = timer_wheel_.Add(fd, deadline);
  idle_timer_ids_[fd] = id;
  UpdateTimerFd();
}

std::uint64_t Worker::NowNs() const {
  timespec ts{};
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
    return 0;
  }
  return static_cast<std::uint64_t>(ts.tv_sec) * kNsPerSec + static_cast<std::uint64_t>(ts.tv_nsec);
}

}  // namespace server
