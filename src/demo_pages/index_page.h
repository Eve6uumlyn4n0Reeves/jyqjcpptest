#pragma once

#include <string_view>

namespace demo_pages {

inline constexpr std::string_view kIndexHtml = R"(<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <title>cxx-http-server</title>
</head>
<body>
  <h1>Welcome</h1>
  <p>This inline page will be embedded into the server binary during later implementation phases.</p>
</body>
</html>
)";

inline constexpr std::string_view kNotFoundHtml = R"(<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <title>404 Not Found</title>
</head>
<body>
  <h1>404 - Not Found</h1>
  <p>The requested resource could not be located.</p>
</body>
</html>
)";

}  // namespace demo_pages
