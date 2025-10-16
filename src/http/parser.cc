#include "http/parser.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <string_view>

namespace http {
namespace {

std::string Trim(std::string_view input) {
  std::size_t begin = 0;
  std::size_t end = input.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(input[begin]))) {
    ++begin;
  }
  while (end > begin && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
    --end;
  }
  return std::string(input.substr(begin, end - begin));
}

bool ExtractPathAndQuery(std::string_view target, std::string& path, std::string& query) {
  auto question = target.find('?');
  if (question == std::string_view::npos) {
    path.assign(target);
    query.clear();
  } else {
    path.assign(target.substr(0, question));
    query.assign(target.substr(question + 1));
  }
  if (path.empty()) {
    path = "/";
  }
  return true;
}

bool ParseRequestLine(std::string_view line, Request& request, std::string& error) {
  auto first_space = line.find(' ');
  auto second_space = std::string_view::npos;
  if (first_space != std::string_view::npos) {
    second_space = line.find(' ', first_space + 1);
  }
  if (first_space == std::string_view::npos || second_space == std::string_view::npos) {
    error = "Malformed request line";
    return false;
  }

  auto method_sv = line.substr(0, first_space);
  auto target_sv = line.substr(first_space + 1, second_space - first_space - 1);
  auto version_sv = line.substr(second_space + 1);

  if (method_sv == "GET") {
    request.method = Method::kGet;
  } else if (method_sv == "HEAD") {
    request.method = Method::kHead;
  } else {
    request.method = Method::kUnsupported;
  }

  request.target.assign(target_sv);
  ExtractPathAndQuery(target_sv, request.path, request.query);
  if (request.path.empty() || request.path.front() != '/') {
    error = "Invalid request target";
    return false;
  }

  if (!version_sv.starts_with("HTTP/") || version_sv.size() < 7) {
    error = "Unsupported HTTP version";
    return false;
  }
  if (version_sv[5] != '1' || version_sv[6] != '.') {
    error = "Unsupported HTTP version";
    return false;
  }
  request.http_major = 1;
  if (version_sv.size() >= 8 && version_sv[7] == '1') {
    request.http_minor = 1;
  } else {
    request.http_minor = 0;
  }

  return true;
}

void LowercaseInPlace(std::string& s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
}

}  // namespace

bool ParseHttpRequest(std::string_view input, Request& request, std::string& error) {
  request.Clear();
  auto header_end = input.find("\r\n\r\n");
  if (header_end == std::string_view::npos) {
    error = "Incomplete request";
    return false;
  }

  auto head = input.substr(0, header_end);
  auto line_end = head.find("\r\n");
  if (line_end == std::string_view::npos) {
    error = "Missing CRLF in request";
    return false;
  }

  auto request_line = head.substr(0, line_end);
  if (!ParseRequestLine(request_line, request, error)) {
    return false;
  }

  if (request.method == Method::kUnsupported) {
    error = "Unsupported method";
    return false;
  }

  std::size_t offset = line_end + 2;
  while (offset < head.size()) {
    auto next = head.find("\r\n", offset);
    if (next == std::string_view::npos) {
      next = head.size();
    }
    if (next == offset) {
      break;
    }
    auto line = head.substr(offset, next - offset);
    auto colon = line.find(':');
    if (colon == std::string_view::npos) {
      error = "Malformed header line";
      return false;
    }
    std::string name(line.substr(0, colon));
    auto value_sv = line.substr(colon + 1);
    std::string value = Trim(value_sv);
    LowercaseInPlace(name);
    request.headers.push_back(Header{std::move(name), std::move(value)});
    offset = next + 2;
  }

  if (request.http_minor == 1) {
    request.connection_close = false;
    if (const std::string* header = request.GetHeader("connection")) {
      std::string lowered = *header;
      LowercaseInPlace(lowered);
      request.connection_close = (lowered == "close");
    }
  } else {
    request.connection_close = true;
    if (const std::string* header = request.GetHeader("connection")) {
      std::string lowered = *header;
      LowercaseInPlace(lowered);
      if (lowered == "keep-alive") {
        request.connection_close = false;
      }
    }
  }

  return true;
}

}  // namespace http
