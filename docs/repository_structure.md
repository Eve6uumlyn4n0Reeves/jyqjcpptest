# Repository Structure (Planned)

```
cxx-http-server/
  CMakeLists.txt
  README.md
  LICENSE
  docs/
    system_design.md
    performance_strategy.md
    implementation_plan.md
    repository_structure.md
  src/
    CMakeLists.txt
    main.cc
    server/
      app_config.h/.cc
      listener.h/.cc
      worker.h/.cc
      connection.h/.cc
      connection_pool.h/.cc
      timers.h/.cc
    http/
      parser.h/.cc
      request.h/.cc
      response.h/.cc
      router.h/.cc
      mime.h/.cc
    file/
      file_loader.h/.cc
    metrics/
      metrics_registry.h/.cc
    util/
      datetime.h/.cc
      logger.h/.cc
      signal_helpers.h/.cc
    demo_pages/
      index_page.h
  public/
    about.html
  tests/
    CMakeLists.txt
    unit/
      http_parser_test.cc
      router_test.cc
      buffer_test.cc
    integration/
      server_integration_test.cc
  scripts/
    build.sh
    run.sh
    sysctl-setup.sh
    bench.sh
  bench/
    wrk-wrapper.sh
    client/
      load_client.cc
  ci/
    github/
      workflows/
        ci.yml
```

## Notes
- `src/demo_pages/index.html.in` is transformed at build time into a header embedding the homepage content.
- `public/` contains static assets served directly via filesystem handlers.
- `tests/` separated into unit and integration suites; additional tooling can live under `tests/tools`.
- `scripts/` hosts developer and benchmarking automation with explicit documentation of usage in `README.md`.
- `ci/` directory isolates continuous integration configuration for portability.
- Documentation lives entirely under `docs/` to keep the repository organized and accessible.
