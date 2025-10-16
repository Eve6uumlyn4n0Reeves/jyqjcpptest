#include "util/signal_helpers.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <pthread.h>
#include <system_error>
#include <unistd.h>

#include "util/logger.h"

namespace util {
namespace {

bool BlockSignals(sigset_t& mask) {
  sigemptyset(&mask);
  sigaddset(&mask, SIGINT);
  sigaddset(&mask, SIGTERM);
  if (pthread_sigmask(SIG_BLOCK, &mask, nullptr) != 0) {
    LOG_ERROR("pthread_sigmask failed: %s", std::strerror(errno));
    return false;
  }
  return true;
}

}  // namespace

int CreateTerminationSignalFd() {
  sigset_t mask;
  if (!BlockSignals(mask)) {
    return -1;
  }

  int fd = signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC);
  if (fd == -1) {
    LOG_ERROR("signalfd creation failed: %s", std::strerror(errno));
  }
  return fd;
}

bool ReadSignal(int fd, signalfd_siginfo& info) {
  const ssize_t expected = static_cast<ssize_t>(sizeof(signalfd_siginfo));
  ssize_t n = ::read(fd, &info, sizeof(info));
  if (n == expected) {
    return true;
  }
  if (n == -1 && errno == EAGAIN) {
    return false;
  }
  if (n == 0) {
    return false;
  }
  LOG_WARN("Unexpected signalfd read size: %zd", n);
  return false;
}

}  // namespace util
