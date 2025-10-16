#pragma once

namespace server {

// Creates and configures a non-blocking listening socket bound to INADDR_ANY:port.
// Returns the socket file descriptor on success, or -1 on failure.
int CreateListeningSocket(int port, bool reuse_port);

}  // namespace server
