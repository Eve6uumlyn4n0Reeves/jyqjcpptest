# Performance Strategy

## Objectives
- Maintain ≥ 10,000 concurrent keep-alive connections with sustainable throughput.
- Deliver ≥ 100,000 requests per second (RPS) for small static responses on an 8+ core server-class CPU.
- Keep average latency below 2 ms on loopback under load while providing stable tail latency (p99 < 15 ms).
- Ensure CPU utilization scales roughly linearly with the number of worker threads until core saturation.


## System Considerations
- Linux kernel 5.4+ recommended for best epoll and tcp stack performance.
- Ensure `ulimit -n` is set to at least 200,000 to accommodate FDs.
- Apply sysctl tuning using `scripts/sysctl-setup.sh` (idempotent):
  - `net.core.somaxconn=65535`
  - `net.ipv4.tcp_max_syn_backlog=262144`
  - `net.core.netdev_max_backlog=250000`
  - `net.ipv4.ip_local_port_range="1024 65535"`
- Disable reverse path filtering when benchmarking on dedicated interfaces.
- Optional: enable `RPS/RFS` for multi-queue NICs to distribute interrupts.


## Application-Level Strategies
### Connection Management
- Use `SO_REUSEPORT` to distribute incoming connections across worker threads without shared locks.
- Set `TCP_NODELAY` for latency-sensitive responses; optionally use `TCP_CORK` around header/body writes for larger payloads.
- Limit per-connection input buffer to 8 KB to avoid memory blow-up.
- Monitor active connections via `/metrics` to detect slow client patterns.

### Event Loop
- Employ edge-triggered epoll with one-shot semantics to minimize wakeups.
- Ensure read/write loops run until `EAGAIN`, otherwise edge-triggered sockets may starve.
- Batch accept operations by looping on `accept4` until `EAGAIN` to reduce syscall overhead.

### Response Optimizations
- Small responses: pre-format headers, use `writev` to send header and body in one syscall.
- Large files: use `sendfile` for zero-copy transfer; ensure file descriptors opened with `O_NONBLOCK`.
- Cache static responses (e.g., 200, 404) and reuse buffers to avoid repeated formatting.
- Date header pre-rendered each second to avoid `strftime` per request.

### Memory and Allocation
- Preallocate connection objects and buffers in pools to avoid runtime `new/delete`.
- Use `pmr::monotonic_buffer_resource` for temporary per-request allocations to reduce fragmentation.
- Align buffers for optimal cache usage; keep connection object size within one cache line where possible.

### Timers and Timeouts
- Header read timeout (default 5s) to mitigate slowloris attacks.
- Idle keep-alive timeout (default 30s) to recycle idle connections.
- Write timeout (default 5s) to prevent blocked writes from stalling the worker.
- Implement timer coalescing to emit fewer timerfd expirations under heavy load.


## Metrics and Observability
- `/metrics` response includes:
  - Total accepted connections
  - Active connections
  - Total requests, per-status counters
  - Sliding 1s/10s RPS windows per worker and aggregated
  - Average and max accept queue depth (if available)
  - Current memory usage of connection pools and file cache
- Lightweight per-worker logs summarizing events (accept failures, backlog warnings, parser errors).
- Optional integration with `perf`/`eBPF` scripts for hotspot analysis.


## Benchmarking Methodology
1. Run `scripts/sysctl-setup.sh` and increase `ulimit -n`.
2. Launch server with `--workers=<num cores>` and `--docroot=./public`.
3. Warm up with a 30s `wrk` run on loopback with `-c 2000` to populate caches.
4. Execute primary benchmark:
   ```
   wrk -t<cores> -c10000 -d60s --latency http://127.0.0.1:8080/
   ```
5. Capture `/metrics` before, during, and after the run to correlate RPS with internal counters.
6. Optionally repeat with large file responses to assess sendfile throughput.
7. Record CPU utilization (`mpstat`, `perf stat`), context switches (`vmstat`), and run queue length.


## Risk Mitigation
- Validate that epoll loop cannot spin: include defensive checks and debug counters.
- Detect partial sends and handle backpressure gracefully; track time spent waiting on `EPOLLOUT`.
- Monitor memory usage; log warnings when connection pool or cache capacity is approached.
- Provide build-time flag to disable logging for pure performance runs.


## Future Enhancements
- Investigate `io_uring` backend with registered buffers and SQPOLL to reduce syscall overhead.
- Implement adaptive load shedding (503) when emerging throughput falls below targets.
- Add histograms for response latency using lock-free ring buffers per worker.
