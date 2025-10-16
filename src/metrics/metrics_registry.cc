#include "metrics/metrics_registry.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <sstream>

namespace metrics {

struct MetricsRegistry::CounterBlock {
  std::atomic<std::uint64_t> total_requests{0};
  std::atomic<std::uint64_t> total_errors{0};
  std::atomic<std::uint64_t> active_connections{0};
  std::atomic<std::uint64_t> status_1xx{0};
  std::atomic<std::uint64_t> status_2xx{0};
  std::atomic<std::uint64_t> status_3xx{0};
  std::atomic<std::uint64_t> status_4xx{0};
  std::atomic<std::uint64_t> status_5xx{0};
};

MetricsRegistry::MetricsRegistry() = default;

MetricsRegistry& MetricsRegistry::Instance() {
  static MetricsRegistry instance;
  return instance;
}

MetricsRegistry::CounterBlock* MetricsRegistry::RegisterThreadLocalBlock() {
  auto block = std::make_unique<CounterBlock>();
  CounterBlock* raw = block.get();
  std::lock_guard<std::mutex> lock(mutex_);
  blocks_.push_back(std::move(block));
  return raw;
}

MetricsRegistry::CounterBlock& MetricsRegistry::ThreadLocalCounters() {
  thread_local CounterBlock* tls_block = nullptr;
  if (tls_block == nullptr) {
    tls_block = RegisterThreadLocalBlock();
  }
  return *tls_block;
}

void MetricsRegistry::IncrementRequests() {
  ThreadLocalCounters().total_requests.fetch_add(1, std::memory_order_relaxed);
}

void MetricsRegistry::IncrementErrors() {
  ThreadLocalCounters().total_errors.fetch_add(1, std::memory_order_relaxed);
}

void MetricsRegistry::IncrementActiveConnections() {
  ThreadLocalCounters().active_connections.fetch_add(1, std::memory_order_relaxed);
}

void MetricsRegistry::DecrementActiveConnections() {
  auto& counters = ThreadLocalCounters();
  auto previous = counters.active_connections.fetch_sub(1, std::memory_order_relaxed);
  if (previous == 0) {
    counters.active_connections.store(0, std::memory_order_relaxed);
  }
}

void MetricsRegistry::IncrementStatus(int status_code) {
  auto& counters = ThreadLocalCounters();
  if (status_code >= 100 && status_code < 200) {
    counters.status_1xx.fetch_add(1, std::memory_order_relaxed);
  } else if (status_code >= 200 && status_code < 300) {
    counters.status_2xx.fetch_add(1, std::memory_order_relaxed);
  } else if (status_code >= 300 && status_code < 400) {
    counters.status_3xx.fetch_add(1, std::memory_order_relaxed);
  } else if (status_code >= 400 && status_code < 500) {
    counters.status_4xx.fetch_add(1, std::memory_order_relaxed);
  } else if (status_code >= 500 && status_code < 600) {
    counters.status_5xx.fetch_add(1, std::memory_order_relaxed);
  }
}

MetricsRegistry::Totals MetricsRegistry::CollectTotals() const {
  Totals totals;
  std::lock_guard<std::mutex> lock(mutex_);
  for (const auto& block_ptr : blocks_) {
    const auto* block = block_ptr.get();
    totals.total_requests += block->total_requests.load(std::memory_order_relaxed);
    totals.total_errors += block->total_errors.load(std::memory_order_relaxed);
    totals.active_connections += block->active_connections.load(std::memory_order_relaxed);
    totals.status_1xx += block->status_1xx.load(std::memory_order_relaxed);
    totals.status_2xx += block->status_2xx.load(std::memory_order_relaxed);
    totals.status_3xx += block->status_3xx.load(std::memory_order_relaxed);
    totals.status_4xx += block->status_4xx.load(std::memory_order_relaxed);
    totals.status_5xx += block->status_5xx.load(std::memory_order_relaxed);
  }
  return totals;
}

std::uint64_t MetricsRegistry::total_requests() const {
  return CollectTotals().total_requests;
}

std::uint64_t MetricsRegistry::total_errors() const {
  return CollectTotals().total_errors;
}

std::uint64_t MetricsRegistry::active_connections() const {
  return CollectTotals().active_connections;
}

std::uint64_t MetricsRegistry::status_1xx() const {
  return CollectTotals().status_1xx;
}

std::uint64_t MetricsRegistry::status_2xx() const {
  return CollectTotals().status_2xx;
}

std::uint64_t MetricsRegistry::status_3xx() const {
  return CollectTotals().status_3xx;
}

std::uint64_t MetricsRegistry::status_4xx() const {
  return CollectTotals().status_4xx;
}

std::uint64_t MetricsRegistry::status_5xx() const {
  return CollectTotals().status_5xx;
}

std::string MetricsRegistry::Snapshot() const {
  Totals totals = CollectTotals();
  std::ostringstream oss;
  oss << "requests_total " << totals.total_requests << "\n";
  oss << "errors_total " << totals.total_errors << "\n";
  oss << "connections_active " << totals.active_connections << "\n";
  oss << "responses_1xx " << totals.status_1xx << "\n";
  oss << "responses_2xx " << totals.status_2xx << "\n";
  oss << "responses_3xx " << totals.status_3xx << "\n";
  oss << "responses_4xx " << totals.status_4xx << "\n";
  oss << "responses_5xx " << totals.status_5xx << "\n";
  return oss.str();
}

}  // namespace metrics
