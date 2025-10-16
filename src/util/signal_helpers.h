#pragma once

#include <sys/signalfd.h>

namespace util {

// Blocks SIGINT and SIGTERM and returns a signalfd file descriptor ready for polling.
// Returns -1 on failure.
int CreateTerminationSignalFd();

// Reads one signalfd_siginfo structure from fd. Returns true if successful.
bool ReadSignal(int fd, signalfd_siginfo& info);

}  // namespace util
