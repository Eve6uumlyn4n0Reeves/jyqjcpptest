#pragma once

#include <string>
#include <string_view>

#include "http/request.h"

namespace http {

// Parses a complete HTTP request head (request line + headers, ending with CRLFCRLF).
// Returns true on success, false on failure, filling `error`.
bool ParseHttpRequest(std::string_view input, Request& request, std::string& error);

}  // namespace http
