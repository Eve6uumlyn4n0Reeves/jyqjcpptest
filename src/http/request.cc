#include "http/request.h"

namespace http {

std::string MethodToString(Method method) {
  switch (method) {
    case Method::kGet:
      return "GET";
    case Method::kHead:
      return "HEAD";
    case Method::kUnsupported:
    default:
      return "UNSUPPORTED";
  }
}

void Request::Clear() {
  method = Method::kUnsupported;
  target.clear();
  path.clear();
  query.clear();
  http_major = 1;
  http_minor = 1;
  connection_close = false;
  headers.clear();
}

const std::string* Request::GetHeader(std::string_view name) const {
  for (const auto& header : headers) {
    if (header.name == name) {
      return &header.value;
    }
  }
  return nullptr;
}

}  // namespace http
