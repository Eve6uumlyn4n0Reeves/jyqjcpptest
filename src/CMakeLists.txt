set(CXX_HTTP_SERVER_SOURCES
  main.cc
  metrics/metrics_registry.cc
  server/app_config.cc
  server/connection.cc
  server/connection_pool.cc
  server/listener.cc
  server/timers.cc
  server/worker.cc
  http/parser.cc
  http/mime.cc
  http/request.cc
  http/response.cc
  http/router.cc
  file/file_loader.cc
  util/logger.cc
  util/datetime.cc
  util/signal_helpers.cc
)

add_executable(cxx_http_server ${CXX_HTTP_SERVER_SOURCES})

target_include_directories(cxx_http_server
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(cxx_http_server
  PRIVATE
    pthread
)

set_target_properties(cxx_http_server PROPERTIES
  OUTPUT_NAME "cxx-http-server"
)
