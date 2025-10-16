#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <memory>
#include <poll.h>
#include <string>
#include <vector>
#include <unistd.h>

#include "demo_pages/index_page.h"
#include "file/file_loader.h"
#include "http/router.h"
#include "metrics/metrics_registry.h"
#include "server/app_config.h"
#include "server/listener.h"
#include "server/worker.h"
#include "util/logger.h"
#include "util/signal_helpers.h"

namespace {

int WaitForTermination(int signal_fd) {
  signalfd_siginfo info{};
  while (true) {
    if (util::ReadSignal(signal_fd, info)) {
      if (info.ssi_signo == SIGINT) {
        LOG_INFO("Received SIGINT, shutting down.");
        return 0;
      }
      if (info.ssi_signo == SIGTERM) {
        LOG_INFO("Received SIGTERM, shutting down.");
        return 0;
      }
      LOG_WARN("Ignored unexpected signal: %u", info.ssi_signo);
      continue;
    }

    pollfd pfd;
    pfd.fd = signal_fd;
    pfd.events = POLLIN;
    pfd.revents = 0;

    int rc = ::poll(&pfd, 1, -1);
    if (rc < 0) {
      if (errno == EINTR) {
        continue;
      }
      LOG_ERROR("poll on signalfd failed: %s", std::strerror(errno));
      return 1;
    }
  }
}

void LogStartupSummary(const server::AppConfig& config) {
  LOG_INFO("cxx-http-server starting");
  LOG_INFO("  port: %d", config.port);
  LOG_INFO("  workers: %zu", config.workers);
  LOG_INFO("  doc root: %s", config.doc_root.c_str());
  LOG_INFO("  max connections: %zu", config.max_connections);
  LOG_INFO("  max header bytes: %zu", config.max_header_bytes);
  LOG_INFO("  keepalive timeout: %d s", config.keepalive_timeout_seconds);
  LOG_INFO("  read timeout: %d s", config.read_timeout_seconds);
  LOG_INFO("  write timeout: %d s", config.write_timeout_seconds);
  LOG_INFO("  reuse port: %s", config.reuse_port ? "true" : "false");
  LOG_INFO("  metrics enabled: %s", config.metrics_enabled ? "true" : "false");
}

}  // namespace

int main(int argc, char* argv[]) {
  auto parse_result = server::ParseAppConfig(argc, argv);
  if (parse_result.error) {
    std::fprintf(stderr, "Error: %s\n\n", parse_result.error->c_str());
    server::PrintAppConfigUsage(argv[0]);
    return 1;
  }
  if (parse_result.show_help) {
    server::PrintAppConfigUsage(argv[0]);
    return 0;
  }

  util::Logger::Initialize(parse_result.config.log_level);
  LogStartupSummary(parse_result.config);

  // Touch metrics singleton early to ensure initialization.
  (void)metrics::MetricsRegistry::Instance();

  http::Router router;
  const std::string doc_root = parse_result.config.doc_root;

  router.Get("/", [](const http::Request&, http::Response& response) {
    response.SetStatus(200, "OK");
    response.SetContentType("text/html; charset=utf-8");
    response.SetBody(demo_pages::kIndexHtml);
  });

  router.Get("/about.html", [doc_root](const http::Request&, http::Response& response) {
    file::DocResult file_result;
    if (!file::ReadFromDocRoot(doc_root, "/about.html", file_result)) {
      response.SetStatus(404, "Not Found");
      response.SetContentType("text/html; charset=utf-8");
      response.SetBody(demo_pages::kNotFoundHtml);
      return;
    }

    response.SetStatus(200, "OK");
    if (!file_result.mime_type.empty()) {
      response.SetContentType(file_result.mime_type);
    } else {
      response.SetContentType("text/html; charset=utf-8");
    }
    if (file_result.type == file::DocResult::Type::kFile) {
      response.SetFileBody(file_result.file_fd, file_result.file_size);
      file_result.file_fd = -1;
    } else {
      response.SetBody(std::move(file_result.content));
    }
  });

  if (parse_result.config.metrics_enabled) {
    router.Get("/metrics", [](const http::Request&, http::Response& response) {
      response.SetStatus(200, "OK");
      response.SetContentType("text/plain; charset=utf-8");
      response.SetBody(metrics::MetricsRegistry::Instance().Snapshot());
    });
  } else {
    LOG_INFO("Metrics endpoint disabled.");
  }

  const std::size_t worker_count = std::max<std::size_t>(1, parse_result.config.workers);
  const std::size_t per_worker_limit = std::max<std::size_t>(
      1, (parse_result.config.max_connections + worker_count - 1) / worker_count);

  int shared_listen_fd = -1;
  if (!parse_result.config.reuse_port) {
    shared_listen_fd = server::CreateListeningSocket(parse_result.config.port, /*reuse_port=*/false);
    if (shared_listen_fd == -1) {
      LOG_ERROR("Failed to create listening socket during bootstrap.");
      return 1;
    }
    if (worker_count > 1) {
      LOG_INFO("SO_REUSEPORT disabled; workers will share a duplicated listening socket.");
    }
  }

  std::vector<std::unique_ptr<server::Worker>> workers;
  workers.reserve(worker_count);
  bool workers_started = true;
  for (std::size_t i = 0; i < worker_count; ++i) {
    auto worker = std::make_unique<server::Worker>(static_cast<int>(i), parse_result.config, router,
                                                  per_worker_limit, shared_listen_fd);
    if (!worker->Start()) {
      LOG_ERROR("Failed to start worker %zu", i);
      workers_started = false;
      break;
    }
    workers.push_back(std::move(worker));
  }

  if (!workers_started) {
    for (auto& worker : workers) {
      worker->Stop();
    }
    for (auto& worker : workers) {
      worker->Join();
    }
    if (shared_listen_fd >= 0) {
      ::close(shared_listen_fd);
    }
    return 1;
  }
  if (shared_listen_fd >= 0) {
    ::close(shared_listen_fd);
    shared_listen_fd = -1;
  }

  int signal_fd = util::CreateTerminationSignalFd();
  if (signal_fd < 0) {
    for (auto& worker : workers) {
      worker->Stop();
      worker->Join();
    }
    LOG_ERROR("Failed to create termination signal fd.");
    return 1;
  }

  LOG_INFO("Bootstrap complete. Waiting for termination signal (Ctrl+C to exit).");
  int rc = WaitForTermination(signal_fd);
  ::close(signal_fd);
  for (auto& worker : workers) {
    worker->Stop();
  }
  for (auto& worker : workers) {
    worker->Join();
  }
  workers.clear();
  LOG_INFO("Shutdown complete.");
  util::Logger::Shutdown();
  return rc;
}
