#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace metrics {

class MetricsRegistry {
 public:
  static MetricsRegistry& Instance();

  void IncrementRequests();
  void IncrementErrors();
  void IncrementActiveConnections();
  void DecrementActiveConnections();
  void IncrementStatus(int status_code);

  std::uint64_t total_requests() const;
  std::uint64_t total_errors() const;
  std::uint64_t active_connections() const;
  std::uint64_t status_1xx() const;
  std::uint64_t status_2xx() const;
  std::uint64_t status_3xx() const;
  std::uint64_t status_4xx() const;
  std::uint64_t status_5xx() const;

  std::string Snapshot() const;

 private:
  struct CounterBlock;

  MetricsRegistry();
  CounterBlock& ThreadLocalCounters();
  struct Totals {
    std::uint64_t total_requests = 0;
    std::uint64_t total_errors = 0;
    std::uint64_t active_connections = 0;
    std::uint64_t status_1xx = 0;
    std::uint64_t status_2xx = 0;
    std::uint64_t status_3xx = 0;
    std::uint64_t status_4xx = 0;
    std::uint64_t status_5xx = 0;
  };
  Totals CollectTotals() const;

  CounterBlock* RegisterThreadLocalBlock();

  mutable std::mutex mutex_;
  std::vector<std::unique_ptr<CounterBlock>> blocks_;
};

}  // namespace metrics
