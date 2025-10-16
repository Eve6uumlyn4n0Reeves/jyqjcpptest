#include "http/router.h"

#include <utility>

namespace http {

void Router::Get(std::string path, Handler handler) {
  routes_[std::move(path)].get_handler = std::move(handler);
}

void Router::Head(std::string path, Handler handler) {
  routes_[std::move(path)].head_handler = std::move(handler);
}

bool Router::Route(const Request& request, Response& response) const {
  auto it = routes_.find(request.path);
  if (it == routes_.end()) {
    return false;
  }
  switch (request.method) {
    case Method::kGet:
      if (it->second.get_handler) {
        it->second.get_handler(request, response);
        return true;
      }
      break;
    case Method::kHead:
      if (it->second.head_handler) {
        it->second.head_handler(request, response);
        return true;
      }
      if (it->second.get_handler) {
        it->second.get_handler(request, response);
        return true;
      }
      break;
    case Method::kUnsupported:
      break;
  }
  return false;
}

}  // namespace http
