# Host benchmarks

Recorded with `tests/bench/render_bench.cpp` on the C++ core (PDFium
chromium/8152, macOS arm64, Release build, 50 iterations after 5 warmup).

Command:

```sh
cmake --build build/release --target docul_render_bench
./build/release/tests/docul_render_bench [fixture.pdf]
```

## hello.pdf (1 page, 595x842 pt text page)

| case          | median_ms | p95_ms | mean_ms | min_ms |
|---------------|-----------|--------|---------|--------|
| render_2x     | 0.212     | 0.249  | 0.218   | 0.200  |
| thumbnail_256 | 0.001     | 0.001  | 0.001   | 0.001  |

## multipage.pdf (10 pages, page 0)

| case          | median_ms | p95_ms | mean_ms | min_ms |
|---------------|-----------|--------|---------|--------|
| render_2x     | 0.251     | 0.315  | 0.266   | 0.239  |
| thumbnail_256 | 0.001     | 0.001  | 0.001   | 0.001  |

Notes:

- `render_2x` uses `no_cache = true`; numbers are single-page renders of small
  vector fixtures on an Apple-silicon host and are not representative of
  mobile devices or image-heavy PDFs.
- `thumbnail_256` hits the bitmap cache on repeat renders, hence ~0 ms.
- Cold open time, cache-hit vs miss, scrolling, and peak memory require
  device-side instrumentation (Phase 11 release validation).
