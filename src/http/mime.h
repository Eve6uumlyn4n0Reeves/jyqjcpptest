#pragma once

#include <string_view>

namespace http {

std::string_view MimeTypeFromPath(std::string_view path);

}  // namespace http
