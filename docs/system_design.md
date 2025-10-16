# Project Overview
The goal is to implement a high-performance HTTP/1.1 server in C++20 targeting modern Linux systems. The server must handle at least 10,000 concurrent keep-alive connections and sustain 100,000 requests per second when serving small static responses. Only POSIX/Linux system APIs are allowed; no third-party networking libraries may be used.


# Requirements
- Linux (x86_64 or aarch64) target, compiled with a modern GCC or Clang.
- HTTP/1.1 support limited to `GET` and `HEAD`.
- Support persistent connections with keep-alive and connection reuse.
- Deliver static responses for `/` (embedded page), `/about.html` (from local filesystem), and `/metrics` (runtime counters).
- Expose correct status codes for success and common error conditions (200, 204, 400, 404, 405, 413, 500).
- Enforce limits on request header sizes and timeouts to guard against resource exhaustion.
- Achieve required performance objectives under loopback or same-host 10 GbE testing with realistic tuning (sysctl, ulimit).
- Provide observability via metrics endpoint and lightweight logging.


# Non-Goals
- TLS/HTTPS and HTTP/2 are explicitly out of scope.
- Dynamic application frameworks (CGI, FastCGI, WSGI) are excluded.
- WebSockets, upgrade headers, request pipelining, chunked transfer encoding, and content compression are optional future enhancements.
- Minimal focus on directory listing or complex routing beyond the demo pages.


# Performance Targets and Model
- Sustain ≥ 100k requests per second with a 200-byte response payload and keep-alive connections.
- Maintain ≤ 4–8 KB per active connection in steady state.
- Keep per-request CPU budget within ~280k cycles on an 8-core, 3.5 GHz system.
- Avoid scalability bottlenecks caused by global locks, heap allocations, or cross-core cache thrashing.


# High-Level Architecture
## Process and Thread Model
- Default runtime uses a **multi-threaded, single-process** design leveraging `SO_REUSEPORT`.
- On startup, an acceptor socket is created with `SO_REUSEADDR | SO_REUSEPORT`, and one worker thread per logical CPU (configurable) calls `bind`, `listen`, and `accept4` on its own socket descriptor.
- Each worker owns an independent `epoll` instance and connection pool, eliminating cross-thread contention.
- Workers optionally pin to CPU cores via `sched_setaffinity` to improve cache locality.

## Event Loop
- Non-blocking sockets with `epoll` using edge-triggered, one-shot semantics (`EPOLLET | EPOLLONESHOT`).
- Worker threads drive an `EpollLoop` that dispatches read, write, error, and timeout events.
- A per-worker `timerfd` integrates with `epoll` to enforce header read and idle keep-alive deadlines using a min-heap scheduler.

## Request Lifecycle
1. `accept4` yields a client FD configured as non-blocking and close-on-exec.
2. Connection is registered with worker-specific `epoll` instance for `EPOLLIN | EPOLLRDHUP | EPOLLONESHOT`.
3. On readable event, worker drains socket until `EAGAIN`, filling a fixed-size input buffer managed by the connection object.
4. A lightweight HTTP parser consumes buffered bytes, generating a `Request` structure once headers complete.
5. Router resolves the handler for the requested path:
   - `/` responds with an embedded `index.html`.
   - `/about.html` reads from `./public/about.html` using the file cache.
   - `/metrics` emits runtime metrics text.
   - Otherwise respond with cached 404 body.
6. Response builder composes status line, headers, and body references. Small responses use `writev`; large files use `sendfile`.
7. Response is flushed in `EPOLLOUT` until complete or `EAGAIN`.
8. Connection resets state for keep-alive or closes based on headers and server limits.


# Module Overview
```
src/
  main.cc                     // Argument parsing and bootstrap
  server/
    app_config.h/.cc          // Runtime configuration parsing and defaults
    listener.h/.cc            // Socket setup with SO_REUSEPORT
    worker.h/.cc              // Worker thread lifecycle, affinity
    connection.h/.cc          // Connection state machine, read/write buffers
    connection_pool.h/.cc     // Per-thread reusable connection objects
    timers.h/.cc              // Min-heap scheduler, timerfd service
  http/
    parser.h/.cc              // HTTP request parser finite-state machine
    request.h/.cc             // Request representation
    response.h/.cc            // Response builder, header templating
    router.h/.cc              // Path dispatch and handler registration
    status_codes.h            // Status code constants and reason phrases
    mime.h/.cc                // File extension to MIME mapping
  file/
    file_loader.h/.cc         // Safe path resolution, small-file cache
  util/
    datetime.h/.cc            // Cached Date header formatting (1 Hz refresh)
    logger.h/.cc              // Asynchronous logger (shared queue + background flush)
    metrics.h/.cc             // Atomic counters, sliding window stats
    scope_guard.h             // Utility helpers
    string_view_utils.h/.cc   // Parsing helpers without allocations
  demo_pages/
    index.html.in             // Embedded at compile time via generated header
  metrics/
    reporter.h/.cc            // `/metrics` handler helpers (exposes counters)
```


# Key Components
## Listener and Workers
- `Listener` sets socket options, binds, and listens.
- Spawns `N` worker threads (`N` defaults to CPU count).
- Each worker duplicates listening socket via `accept4` loop with error backoff.
- Workers manage connection pools sized to a configurable max (default 32k per worker).

## Connection State
- Tracks FD, input buffer usage, output iovecs, optional `sendfile` descriptor, keep-alive state, parser status, and deadlines.
- Per-worker connection pool pre-allocates objects and buffers, eliminating heap churn when handling bursts of new clients.
- Input buffers reuse the same `std::string` storage across requests; output headers/bodies reset in-place to avoid reallocations.

## HTTP Parsing
- FSM processes request line, headers, and CRLF terminators.
- Validates method (`GET`, `HEAD`), HTTP version (1.0/1.1), and host header for HTTP/1.1 compliance.
- Enforces total header size limit (default 8 KB) and per-line limits.
- Rejects control characters and directory traversal sequences in path.

## Routing and Response
- `Router` maintains static mapping of path to handler functions (no dynamic allocation per request).
- Response builder reuses static header templates; only Content-Length, Content-Type, Date, and Connection vary per response.
- Date header pre-rendered once per second via worker timer.
- Keep-alive decision derived from request headers, server default, and error conditions.

## File Handling
- `file::ReadFromDocRoot` normalizes request paths, rejects `..` traversal, and reads files relative to the configured docroot.
- A lightweight in-memory cache retains recently served small files keyed by absolute path and invalidated via `last_write_time`.
- Large files bypass the cache: they're opened with `O_CLOEXEC` and transferred via `sendfile` (Linux) or a fall-back chunked copy, avoiding user-space buffering.

## Timeouts
- Header read timeout (e.g., 5 seconds) ensures slowloris-style clients are dropped.
- Idle keep-alive timeout (e.g., 30 seconds) closes unused connections.
- Write timeout (e.g., 5 seconds) handles stalled clients.
- `Timers` module maintains min-heap keyed by deadline and integrates with `timerfd`.

## Metrics and Logging
- Metrics: thread-local counters aggregate total connections, active connections, status-class tallies, errors, and total requests; `/metrics` reads a consistent snapshot across workers.
- `/metrics` exposes plain-text output suitable for scraping or manual inspection.
- Logging: severity-based filtering with a shared queue guarded by a dedicated flush thread; fatal messages drain the queue before aborting to preserve ordering.


# Memory Management
- Per-worker connection pools recycle connection objects, headers, and buffers to minimize allocations under load.
- Response builder caches status-line templates and only recomputes per-request fields (Date, Connection, Content-Length).
- Large static files stream via `sendfile`, bypassing intermediate copies; small files remain hot in the in-memory cache.


# Concurrency and Synchronization
- Workers operate independently; no shared mutable state on request path.
- Shared read-mostly data (MIME tables, static responses) stored in read-only memory.
- Metrics aggregated per worker, then summed lazily when `/metrics` is requested to minimize cross-thread contention. Use atomic counters only when necessary.
- Logging queue is per-worker with background flush thread to avoid synchronization bottlenecks; global logging can be disabled in high-performance mode.


# Failure Handling
- Graceful error handling for short reads, resets, malformed requests, and write errors.
- Catch signals (`SIGINT`, `SIGTERM`) via `signalfd` to initiate graceful shutdown: stop accepting new connections, drain existing ones, then exit.
- Provide configurable maximum connections; reject new connections with 503 when resource limits approached.


# Configuration
- Command-line flags (parsed in `main.cc`):
  - `--port`
  - `--workers`
  - `--docroot`
  - `--max-connections`
  - `--max-header-bytes`
  - `--keepalive-timeout`
  - `--read-timeout`
  - `--write-timeout`
  - `--log-level`
  - `--metrics-enabled`
- Optional TOML configuration file parsed at startup to override defaults.
- Environment variable overrides for container environments (e.g., `SERVER_WORKERS`).


# Build and Tooling
- Use CMake with out-of-source builds; require C++20 and link with `pthread`.
- Provide `scripts/build.sh` and `scripts/run.sh` helpers.
- Provide `scripts/sysctl-setup.sh` to apply recommended kernel tuning (idempotent).
- Provide `bench/` directory with simple `wrk` wrapper and custom epoll-based load generator (future phase).


# Testing and Validation Plan
- Unit tests: parser, router, connection state transitions, buffer utilities (using `gtest` or lightweight custom harness if testing without external deps).
- Integration tests: spin up server, send HTTP requests via Python or custom C++ client verifying responses and keep-alive behavior.
- Performance tests: instructions for running `wrk` from repo; gather metrics output.
- Include continuous integration script (GitHub Actions) for build and unit tests on Linux.


# Documentation Roadmap
- `README.md`: project overview, build instructions, usage.
- `docs/system_design.md`: this document.
- `docs/performance_strategy.md`: deeper dive into tuning, instrumentation, and benchmarking methodology.
- `docs/module_api.md`: API references for key modules once implemented.
- `docs/implementation_plan.md`: phased delivery checklist aligning with code milestones.


# Implementation Phases
1. **Bootstrap**: CLI parsing, configuration loading, static assets, minimal event loop, and stub HTTP responder.
2. **Core Networking**: Listener, worker threads, epoll integration, connection pool, basic GET handling.
3. **HTTP Parsing and Routing**: Full parser, router, static responders, error handling.
4. **Performance Enhancements**: sendfile integration, zero-copy responses, metrics, logging, timers.
5. **Tuning and Testing**: Benchmark scripts, documentation updates, CI integration.


# Risks and Mitigations
- **Epoll edge-triggered starvation**: ensure loops read/write until `EAGAIN`.
- **Header parsing bugs**: extensive unit tests with malformed inputs.
- **Resource exhaustion**: apply connection caps, verify cleanup paths, monitor metrics.
- **Thread affinity portability**: make CPU pinning optional; log warnings if unsupported.
- **Benchmark reproducibility**: ship scripts and documentation with recommended sysctls and measurement methodology.


# Dependencies
- No third-party networking libraries.
- Optional lightweight dependencies for testing (e.g., GoogleTest) can be embedded as subtree or fetched via CMake `FetchContent` in later phase.
- Rely on glibc/libstdc++ present on target system; avoid GNU-extensions not widely supported.


# Success Criteria
- Server boots, serves demo pages, exposes metrics.
- Sustains target concurrency and throughput under synthetic load.
- Codebase organized to support future features (HTTP/1.1 pipeline, gzip, io_uring) without major refactor.
- Documentation kept current with implementation, enabling new contributors to extend the server.
