#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "http/request.h"
#include "http/response.h"

namespace http {

class Router {
 public:
  using Handler = std::function<void(const Request&, Response&)>;

  void Get(std::string path, Handler handler);
  void Head(std::string path, Handler handler);

  bool Route(const Request& request, Response& response) const;

 private:
  struct RouteEntry {
    Handler get_handler;
    Handler head_handler;
  };

  std::unordered_map<std::string, RouteEntry> routes_;
};

}  // namespace http
