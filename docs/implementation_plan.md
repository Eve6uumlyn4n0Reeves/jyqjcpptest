# Implementation Plan

## Phase 0: Foundations
- Create basic repository layout, including `src`, `include` (if needed), `docs`, `scripts`, `public`, and `tests`.
- Write `CMakeLists.txt` with targets for the server binary and unit tests.
- Provide `README.md` with build prerequisites and quick start.
- Add `scripts/build.sh` and `scripts/run.sh` to streamline developer workflow.

## Phase 1: Configuration and Bootstrap
- Implement `AppConfig` to parse command-line flags and optional config file.
- Set up logging infrastructure (stubbed) and metrics counters (stubbed) to be expanded later.
- Implement signal handling using `signalfd` to support graceful shutdown.
- Deliver minimal `main.cc` that initializes config, logging, metrics, listener, and worker threads (no real HTTP yet).

## Phase 2: Networking Core
- Implement `Listener` with `SO_REUSEPORT`, `accept4`, and non-blocking sockets.
- Build `Worker` abstraction with its own `epoll` instance and event loop.
- Implement `Connection` object with read/write buffers and state machine scaffolding.
- Add per-worker connection pool and timer management (deadlines tracked but no full HTTP parse yet).
- Support reading raw bytes and echoing a simple static response for smoke testing.

## Phase 3: HTTP Parser and Routing
- Implement HTTP request parser covering request line, headers, and keep-alive logic.
- Create `Request`, `ResponseBuilder`, and `Router` modules.
- Embed `/` page content at compile time and serve `/about.html` from `public` directory.
- Implement `/metrics` handler returning stubbed data.
- Handle error responses (400, 404, 405, 413, 500) with static bodies.
- Add persistent connection handling with proper reset of connection state.

## Phase 4: Performance Features
- Integrate `writev` optimization for all small responses.
- Implement `sendfile` path for larger static files.
- Add Date header caching and template-based header generation.
- Complete metrics implementation (counters, sliding windows) and `/metrics` output.
- Wire up logging with async buffering and severity filters.
- Implement timeouts (read, write, idle) via timerfd-driven scheduler.
- Add connection limit enforcement and shedding strategy.

## Phase 5: Testing and Benchmarking
- Author unit tests for parser, router, metrics, and connection state resets.
- Provide integration test harness (e.g., Python scripts or custom client).
- Create benchmarking helper scripts and document usage in `docs/performance_strategy.md`.
- Validate requirements: 10k concurrent keep-alive connections and 100k RPS targets.
- Document tuning results and known bottlenecks.

## Phase 6: Polish and Future Work
- Refine documentation (API reference, troubleshooting guide).
- Consider optional features (gzip, directory listing, configurable routes).
- Evaluate `io_uring` backend viability for further performance gains.
- Prepare release notes, versioning scheme, and packaging instructions.
