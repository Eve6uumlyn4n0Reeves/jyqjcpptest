cmake_minimum_required(VERSION 3.20)

project(cxx_http_server VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(CXX_HTTP_ENABLE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

add_compile_options(
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall>
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wextra>
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wpedantic>
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wconversion>
  $<$<AND:$<BOOL:${CXX_HTTP_ENABLE_WARNINGS_AS_ERRORS}>,$<CXX_COMPILER_ID:GNU,Clang,AppleClang>>:-Werror>
)

add_subdirectory(src)

enable_testing()
add_subdirectory(tests)
