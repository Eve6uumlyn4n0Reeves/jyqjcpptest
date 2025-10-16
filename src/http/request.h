#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace http {

enum class Method {
  kGet,
  kHead,
  kUnsupported,
};

struct Header {
  std::string name;
  std::string value;
};

struct Request {
  Method method = Method::kUnsupported;
  std::string target;  // full request-target (may include query)
  std::string path;    // path component without query or fragment
  std::string query;   // query component without '?'
  int http_major = 1;
  int http_minor = 1;
  bool connection_close = false;
  std::vector<Header> headers;

  void Clear();
  const std::string* GetHeader(std::string_view name) const;
};

std::string MethodToString(Method method);

}  // namespace http
