# cxx-http-server

High-performance HTTP/1.1 server in C++20 targeting Linux with pure system APIs and aggressive performance goals (≥10,000 concurrent connections, ≥100,000 RPS).


## Status
- Phase 0 (project scaffolding) complete.
- Phase 1 (bootstrap configuration/logging/metrics stubs) complete.
- Phase 2 (networking core skeleton) complete.
- Phase 3 (HTTP parser, router, demo routes) underway.
- Worker bootstrap now supports both `SO_REUSEPORT` fan-out and a shared listener fallback when the flag is disabled.
- Static file responses are cached in-process with `last_write_time` invalidation to reduce disk reads on hot paths.
- `/metrics` routing honours the `--metrics=` flag and exposes per-thread aggregated counters.
- Per-worker 连接池复用连接对象，静态资源根据体积选择内存缓存或 `sendfile` 零拷贝，日志改为异步写入降低阻塞。
- Refer to `docs/implementation_plan.md` for roadmap.


## Prerequisites
- Linux with CMake ≥ 3.20.
- GCC ≥ 11 or Clang ≥ 13 with C++20 support.
- `ninja` (optional) for faster builds.
- macOS 开发机如使用 `python3 -m pip install --user cmake` 安装，可将 `~/Library/Python/3.9/bin`（或对应版本目录）加入 `PATH` 以便直接调用 `cmake`/`ctest`。


## Build
```bash
cmake -S . -B build -G Ninja
cmake --build build
```


## Run
```bash
./build/cxx-http-server --help
```

The current binary parses command-line flags, initializes logging/metrics stubs, and waits for termination signals. Networking functionality arrives in later phases.

## Benchmark Helpers
- `scripts/bench.sh` runs a canned `wrk` invocation (requires `wrk` on PATH).


## Documentation
- `docs/system_design.md` – complete architecture and module design.
- `docs/performance_strategy.md` – tuning approach and benchmarking guidance.
- `docs/implementation_plan.md` – phased delivery checklist.
- `docs/repository_structure.md` – planned directory layout.
