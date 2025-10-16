#include "server/listener.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <unistd.h>

#include <netinet/in.h>
#include <sys/socket.h>

#include "util/logger.h"

namespace server {

namespace {

bool SetSocketOptions(int fd, bool reuse_port) {
  int optval = 1;
  if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval)) == -1) {
    LOG_ERROR("setsockopt(SO_REUSEADDR) failed: %s", std::strerror(errno));
    return false;
  }
  if (reuse_port) {
#ifdef SO_REUSEPORT
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &optval, sizeof(optval)) == -1) {
      LOG_ERROR("setsockopt(SO_REUSEPORT) failed: %s", std::strerror(errno));
      return false;
    }
#else
    LOG_WARN("SO_REUSEPORT requested but not supported by this platform.");
#endif
  }
  return true;
}

bool BindSocket(int fd, int port) {
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(static_cast<uint16_t>(port));

  if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == -1) {
    LOG_ERROR("bind() failed: %s", std::strerror(errno));
    return false;
  }
  return true;
}

}  // namespace

int CreateListeningSocket(int port, bool reuse_port) {
  int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd == -1) {
    LOG_ERROR("socket() failed: %s", std::strerror(errno));
    return -1;
  }

  if (!SetSocketOptions(fd, reuse_port)) {
    ::close(fd);
    return -1;
  }

  if (!BindSocket(fd, port)) {
    ::close(fd);
    return -1;
  }

  if (listen(fd, SOMAXCONN) == -1) {
    LOG_ERROR("listen() failed: %s", std::strerror(errno));
    ::close(fd);
    return -1;
  }

  return fd;
}

}  // namespace server
