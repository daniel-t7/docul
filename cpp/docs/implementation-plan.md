# Implementation Plan — `docul` C++ Core

> Companion to [`technical_documentation_and_development_plan.md`](../../docs/technical_documentation_and_development_plan.md).
> This plan covers **only Layer 1 (the C++ core in `cpp/`)**. Platform wrappers (`android/`, `ios/`) and the
> TypeScript layer (`src/`) are out of scope here and will get their own plans.

---

## 1. Research Summary — PDFium

### 1.1 What PDFium is
- Google's open-source PDF engine (Apache/BSD-style licensed, used by Chromium). C API in `public/*.h`.
- Renders pages to device-independent bitmaps (`FPDFBitmap_*`, 4 bytes/px, BGRx/BGRA byte order).
- Handles parsing, fonts, encryption, annotations (render-only in MVP), text extraction, forms (XFA needs V8).

### 1.2 API surface relevant to the MVP core

| Area | Key functions | Notes |
| :--- | :--- | :--- |
| Lifecycle | `FPDF_InitLibraryWithConfig`, `FPDF_DestroyLibrary` | Call **once per process** before anything else |
| Loading | `FPDF_LoadDocument` (path, UTF-8), `FPDF_LoadMemDocument64` (buffer), `FPDF_LoadCustomDocument` | Buffer must stay valid while doc is open |
| Errors | `FPDF_GetLastError` → `FPDF_ERR_FILE/FORMAT/PASSWORD/SECURITY/PAGE/UNKNOWN` | Checked right after a failed load |
| Document | `FPDF_GetPageCount`, `FPDF_GetPageSizeByIndexF` (points, 1 pt = 1/72") | |
| Pages | `FPDF_LoadPage`, `FPDF_ClosePage`, `FPDF_GetPageWidthF/HeightF`, `FPDF_GetPageBoundingBox` | Page handles are cheap-ish; cache them |
| Rendering | `FPDFBitmap_Create/Ex`, `FPDFBitmap_FillRect`, `FPDF_RenderPageBitmap` (integer rect) or `FPDF_RenderPageBitmapWithMatrix` (zoom/clip) | `FPDF_ANNOT` flag renders non-interactive annotations; `FPDF_LCD_TEXT` for LCD text AA |
| Thumbnails | `FPDFPage_GetThumbnailAsBitmap` (embedded) | Fallback: render page at small scale — most PDFs lack embedded thumbs |
| Coordinates | `FPDF_DeviceToPage`, `FPDF_PageToDevice` | Needed later for link taps / text selection |
| Future: streaming | `fpdf_dataavail.h` (`FPDFAvail_*`) | Linearized (remote) PDFs — phase 2+ |
| Future: progressive | `fpdf_progressive.h` (`FPDF_RenderPageBitmap_Start/Continue/Close`) | Non-blocking render loop — phase 2+ |
| Future: text | `fpdf_text.h` (`FPDFText_LoadPage`, `FPDFText_GetText`, `FPDFText_Find*`) | Search/copy — phase 2+ |

### 1.3 Critical constraint — thread safety
**None of the PDFium APIs are thread-safe.** The official `fpdfview.h` states calls must be serialized
(a single thread, or a global mutex). Concurrent calls corrupt shared caches/allocators and crash the process.
This is *the* dominant design constraint: our core must serialize every PDFium call behind one global lock
and expose a controlled concurrency model (see §5).

### 1.4 Binary distribution — `bblanchon/pdfium-binaries`
Building PDFium from source requires Chromium's `depot_tools`/GN/Ninja toolchain (~1–2 h per matrix cell,
Linux runners for Android). For development speed and reproducibility we use the community prebuilt
binaries ([bblanchon/pdfium-binaries](https://github.com/bblanchon/pdfium-binaries)), rebuilt weekly since 2017:

- Current pinned version: **`chromium/8152` → PDFium 159.0.8152.0** (non-V8, non-XFA build).
- Build args of the prebuilt: `pdf_enable_v8=false`, `pdf_enable_xfa=false`, `is_debug=false`,
  `pdf_is_standalone=true`, Android `minSdk 23`. Fits our MVP (no forms/JS yet, smaller .so).
- Verified in research: package layout is `include/` (all public headers + `cpp/fpdf_scopers.h`),
  `lib/` (`libpdfium.so` / `libpdfium.dylib` + `pdfium.framework` on iOS), `PDFiumConfig.cmake`
  (CMake `find_package(PDFium)` support), `licenses/`, `VERSION`, `args.gn`.
- Platform coverage we need: Android `arm`/`arm64`/`x64`/`x86`; iOS `device-arm64`,
  `simulator-arm64`/`simulator-x64`; (macOS `arm64`/`x64` for host-side unit tests and CI).
- **Android `.so` segments are 16 KB-aligned (0x4000)** → Android 15+ ready (verified via ELF program headers).
- iOS caveat: App Store **rejects standalone `.dylib`** → we must ship `pdfium.framework`
  (present in the iOS archives) inside the pod/xcframework, not the dylib.

Alternative considered: building from source gives control and static libs (bblanchon ships only shared),
but adds a heavy CI toolchain. Decision: **prebuilt binaries, pinned + SHA-256-verified**; source builds
stay possible later via the upstream `build.sh -s` route if we need static linking or custom flags.

---

## 2. Goals and Non-Goals (Core MVP)

**Goals**
1. Load local PDFs (file path and in-memory buffer) with optional password.
2. Report document metadata: page count, per-page size in points.
3. Render any page to a raw pixel bitmap at an arbitrary scale/rotation, format suitable for
   Android `Bitmap` (RGBA) and iOS `CGImage` (BGRA) without extra copies where possible.
4. Render thumbnails (embedded thumbnail when present, else scaled render).
5. Deterministic error reporting mapped to a stable `docul` error enum.
6. Serialized, safe access from any number of caller threads.
7. Bounded memory: LRU eviction of page handles and rendered bitmaps.
8. A C ABI (`docul.h`) that Swift/Kotlin/JNI can bind without C++ mangling issues.
9. Host-runnable unit tests + golden-image tests + benchmarks.

**Non-goals (deferred)**
- Annotations (create/edit), forms, signatures — Enterprise tier.
- Text extraction/search, links, outline (bookmarks) — phase 2 of the core.
- Progressive rendering and linearized remote loading — phase 2 of the core.
- Platform wrappers and JSI/Expo module plumbing — separate plans.

---

## 3. Core Architecture

```text
                    ┌────────────────────────────────────────────────┐
                    │  cpp/                                          │
                    │                                                │
  callers ── C ──▶ │  include/docul/docul.h        (C ABI, stable)  │
                    │         │                                      │
                    │         ▼                                      │
                    │  include/docul/*.hpp ── src/ (C++ core)        │
                    │    PdfiumGlobal   ── one global mutex + init   │
                    │    Document / Page ── RAII over FPDF handles   │
                    │    Renderer       ── bitmap pipeline           │
                    │    PageCache (LRU) / BitmapCache (LRU, budget) │
                    │         │                                      │
                    │         ▼                                      │
                    │  third_party/pdfium/<plat>/  (prebuilt, pinned)│
                    └────────────────────────────────────────────────┘
```

### 3.1 Directory structure

```text
cpp/
├── CMakeLists.txt                 # root: options, presets, warnings, subdirs
├── CMakePresets.json              # debug / release / debug-asan (ASan+UBSan) presets
├── cmake/
│   └── FindPDFium.cmake           # locate third_party/pdfium/<platform> (wraps PDFiumConfig.cmake)
├── include/docul/
│   ├── docul.h                    # PUBLIC C ABI — the only header platform code includes
│   ├── docul_types.h              # opaque handles, enums, result struct
│   ├── document.hpp               # C++ public API (internal consumers)
│   ├── page.hpp                   # RAII page wrapper (borrowed from the page cache)
│   ├── render.hpp                 # RenderRequest, PixelView, RenderedBitmap, Thumbnail
│   ├── page_cache_fwd.hpp         # public PageCacheStats (Document exposes metrics)
│   └── error.hpp
├── src/
│   ├── pdfium_global.cpp/.hpp     # init/destroy, global mutex, library config
│   ├── document.cpp               # load/close, metadata
│   ├── document_impl.hpp          # internal Document state (pimpl definition)
│   ├── page.cpp                   # page RAII + size/bbox
│   ├── renderer.cpp               # scale calc, bitmap create, fill, render, regions
│   ├── thumbnail.cpp              # embedded thumb or scaled render
│   ├── bitmap_payload.cpp/.hpp    # refcounted pixels + deferred dispose queue
│   ├── page_cache.cpp             # LRU of FPDF_PAGE handles per document
│   ├── bitmap_cache.cpp           # LRU of rendered bitmaps (byte-budget, Phase 3)
│   ├── c_abi.cpp                  # implements docul.h on top of the C++ classes
│   └── error.cpp                  # FPDF_GetLastError → docul_error mapping
├── tests/
│   ├── CMakeLists.txt
│   ├── fixtures/                  # small PDFs: empty, 1-page, multipage, encrypted, corrupt, rotated, thumb
│   ├── unit/                      # GoogleTest suites (document, page, cache, render, region, lifetime, golden)
│   ├── support/                   # test-only helpers (SHA-256)
│   ├── golden/                    # pixel SHA-256 goldens (`*.sha`), DOCUL_UPDATE_GOLDENS=1
│   └── bench/                     # render-time benchmarks (optional target)
├── scripts/
│   └── fetch-pdfium.sh            # downloads pinned release archives, verifies SHA-256
└── third_party/
    └── pdfium/                    # gitignored; populated by fetch-pdfium.sh
        ├── host/                  # macOS arm64/x64 (unit tests, CI)
        ├── android/{arm,arm64,x64,x86}/
        └── ios/{device-arm64,simulator-arm64,simulator-x64}/
```

---

## 4. C++ Core Design

### 4.1 `PdfiumGlobal` (library lifecycle + lock)
- `std::once_flag`-guarded `FPDF_InitLibraryWithConfig` (config v2, no V8, no user font paths).
- Owns the **global `std::recursive_mutex`** guarding every PDFium call. Recursive, because
  deferred bitmap destruction (§4.7) can run nested inside a render critical section.
- `DestroyLibrary()` only when the last document handle is released (refcount) — or explicitly
  by the embedder at engine destroy; PDFium must not be torn down while documents are open.
- A `PdfiumLock` RAII guard helper (`std::lock_guard` alias) so every public method that touches
  PDFium locks in exactly one visible place.

### 4.2 `Document`
- Wraps `FPDF_DOCUMENT`. Constructed from path (UTF-8) or memory span (core keeps the buffer alive —
  `std::vector<uint8_t>` owned by the document, since `FPDF_LoadMemDocument64` requires the buffer
  to outlive the doc).
- Optional password (`std::optional<std::string>`, passed as Latin-1/UTF-8; PDFium auto-converts).
- On failure, immediately reads `FPDF_GetLastError()` (under the same lock!) and throws/returns
  a `Result<T>` — no error codes read after the lock is released.
- Provides `page_count()`, `page_size_points(index)`.
- Owns the `PageCache` for its pages.

### 4.3 `Page`
- RAII over `FPDF_LoadPage`/`FPDF_ClosePage`, plus `width_points/height_points`,
  `bounding_box`, `rotation` from the page dict (`FPDFPage_GetRotation`).
- Never constructed directly — `Document::get_page(index)` goes through the `PageCache`.

### 4.4 `Renderer`
Input: `RenderRequest { page_index, target_size_px | scale, rotation (0/90/180/270 additional),
flags, pixel_format }`.

Pipeline (all under the global lock, holding `Page` from the cache):
1. Compute destination size: `round(page_width_pt * scale)` etc.; clamp to a safety max
   (e.g. 8192 px per side, or `maxTextureSize` from the caller) to avoid OOM on absurd zooms.
2. `FPDFBitmap_CreateEx(w, h, FPDFBitmap_BGRA, nullptr, 0)` (own the buffer).
3. `FPDFBitmap_FillRect(0xFFFFFFFF)` (white background — PDF pages are conceptually white,
   PDFium does not paint a background).
4. `FPDF_RenderPageBitmap(bitmap, page, 0, 0, w, h, rotate, flags)` where `rotate` composes
   the page's intrinsic rotation with the caller's. Default flags: `FPDF_ANNOT`
   (render non-interactive annotations).
5. Return `RenderedBitmap` — a lightweight handle holding a `std::shared_ptr` to an immutable
   `BitmapPayload` (§4.7) that owns the `FPDF_BITMAP` and exposes
   `{width, height, stride, format, const uint8_t* data}`. Format conversion (BGRA→RGBA swizzle)
   happens **only if requested** (Android needs RGBA): a `convert_to_rgba()` step done outside
   the global lock so we don't hold it during a pure-memory pass.

Zoom/tile rendering (groundwork, full use later in the view layer):
`FPDF_RenderPageBitmapWithMatrix` renders an arbitrary affine region — the C ABI takes a
`clip_rect` + `matrix` variant (`docul_render_page_region`) so the future `<PdfView>` can
render only the visible viewport at high zoom without a giant intermediate bitmap.

### 4.5 `Thumbnail`
1. Try `FPDFPage_GetThumbnailAsBitmap` (embedded thumbnail — nearly free).
2. Else render the page at a small target size (default longest side ~256 px) via the normal pipeline.
3. Return the same `RenderedBitmap` type, tagged with the source (`embedded` / `rendered`) —
   embedded thumbs can be stale/low-quality; the platform layer decides whether to prefer re-render.

### 4.6 Caches
- **`PageCache`** (per `Document`): LRU of `Page` handles, default capacity ~5 pages
  (visible page ± neighbors). Evicted handles closed via `FPDF_ClosePage` — page load *and*
  eviction both happen under the PDFium lock, so a render can never race a page being closed
  (pages are never exposed outside the core, unlike pixel data).
- **`BitmapCache`** (per-document, keyed by `page_index + dimensions + scale_bucket + rotation + flags + format`;
  document ownership provides the document-id isolation):
  byte-budgeted LRU (default budget e.g. 96 MB, configurable). Renders populate the cache; entries
  are `std::shared_ptr<BitmapPayload>`. **Eviction only *forgets* an entry** — it drops the cache's
  shared reference and removes the key, but never destroys pixel memory directly (§4.7). A payload
  that still has other owners (open views, live handles) survives eviction *detached* until the
  last owner releases it; an evicted payload with no remaining owners is destroyed via the deferred
  dispose queue.
- Cache keys round the scale into buckets (e.g. 10% granularity) to avoid unbounded key growth
  during pinch-zoom; exact-scale renders bypass the cache via a `no_cache` flag.
- Metrics hooks (hit/miss/evicted bytes) — cheap counters exposed in a debug header; the
  platform layer later wires them into the JS perf monitoring from the tech doc.
- **Lock order (deadlock rule):** cache operations take only the small cache mutex; PDFium calls
  take only the global PDFium lock; `FPDFBitmap_Destroy` is *never* called while holding the cache
  mutex (it goes through the dispose queue instead). This forbids an ABBA deadlock between the two.

### 4.7 Bitmap ownership and lifetime model (eviction vs. zero-copy readers)

The naive combination of an LRU bitmap cache with zero-copy pixel views is a use-after-free:
eviction that calls `FPDFBitmap_Destroy` while an external thread is still memcpy-ing from a locked
view frees memory under the reader. The same race exists between `docul_bitmap_destroy` and an
already-open view. Lifetime is therefore refcounted end-to-end:

**Object model**

```text
BitmapPayload                        (internal, immutable)
  ├─ FPDF_BITMAP + {w, h, stride, format, const uint8_t* pixels}
  └─ destroyed only by its custom deleter (see destruction pipeline below)

shared_ptr<BitmapPayload> owners:
  1. docul_bitmap* handle            (C ABI handle)
  2. BitmapCache entry               (LRU slot)
  3. docul_pixel_view                (each open lock/view)
```

**Rules**
1. Pixel memory is freed **only when the last owner drops its `shared_ptr`** — never while a view
   is open, a handle is alive, or the cache holds the entry. Eviction and `docul_bitmap_destroy`
   merely *drop references*; they cannot yank memory out from under a reader.
2. `docul_bitmap_lock` copies the `shared_ptr` into the new view (atomic refcount — race-free
   against concurrent eviction on another thread). Multiple views per bitmap are allowed, up to a
   configurable cap (`too_many_views` error) so pinned memory stays bounded.
3. `docul_view_release(view)` drops only the view's reference — the bitmap handle is unaffected.
4. Reading pixels through a view requires **no** PDFium lock (plain memory read on refcount-protected
   storage), so readers never block or contend with renders.

**Destruction pipeline (the subtle part)**
`FPDFBitmap_Destroy` is a PDFium call and must be serialized with renders — but the last
`shared_ptr` reference can drop on *any* thread (reader's view release, cache eviction, handle
destroy), possibly nested inside a render critical section or while the cache mutex is held.
Destruction therefore never happens inline in the deleter:
- The `BitmapPayload` deleter enqueues the payload into a global **dispose queue** (tiny
  mutex-protected list; no PDFium calls, no other locks taken).
- A drain step runs at safe points — after cache operations release their mutexes, after
  `docul_view_release`, after renders — popping payloads and calling `FPDFBitmap_Destroy` under
  the PDFium lock (the recursive `PdfiumLock` makes nested acquisition safe).
- Between enqueue and drain the payload is logically dead but physically alive; it is
  unobservable (zero owners ⇒ zero readers) and transiently counts toward RSS. Drains are
  frequent, bounding this slack to the queue's short lifetime.

**Consequences**
- No use-after-free *by construction*: readers hold a reference, so memory cannot be freed while
  they read. Evicted-but-pinned payloads are detached, not destroyed.
- No ABBA deadlock: the cache mutex and the PDFium lock are never held simultaneously across a
  destroy (see the lock-order rule in §4.6).
- Deferred frees make peak RSS = cache budget + bytes pinned by open views/handles + dispose-queue
  slack — each term bounded. The memory-budget test (§9, Phase 3) measures with views closed and
  again with views deliberately held, validating both bounds.

### 4.8 Error model
```cpp
enum class docul_error : int32_t {
  ok = 0,
  // pdfium-mapped
  unknown = 1, file = 2, format = 3, password = 4, security = 5, page = 6,
  // docul-specific (start at 100, stable ABI)
  library_not_initialized = 100, invalid_handle = 101, invalid_argument = 102,
  out_of_memory = 103, page_out_of_range = 104, render_aborted = 105,
  too_many_views = 106, // per-bitmap view cap exceeded; bounds pinned memory (§4.7)
};
struct docul_result { docul_error code; char message[256]; };
```
- Every C ABI function returns `docul_result` (or takes an out-`docul_result*`).
- FPDF codes map 1:1 for the first block; mapped inside `error.cpp` immediately after the failed
  call while still holding the lock (last-error is global and racy otherwise).

---

## 5. Threading and Concurrency Model

PDFium is single-threaded (§1.3). Our model:

1. **One global mutex** (`PdfiumGlobal::lock()`) serializes every FPDF call. Non-negotiable.
2. **The C ABI is synchronous** — callers (Swift async / Kotlin coroutines / JSI promises later)
  decide how to schedule calls off the UI thread. The core does not invent its own event loop.
3. Pure-memory work that does not touch PDFium (BGRA→RGBA swizzle, cache bookkeeping, hashing)
  runs **outside** the lock to keep render throughput reasonable.
4. Pixel reads through locked views run **outside every lock** — plain memory reads on
   refcount-protected payloads (§4.7): they neither block renders nor can be evicted
   underneath the reader.
5. Documented contract in `docul.h`: all functions are thread-safe; any function may block while
   another render is in flight (bounded by render time of one page).
6. Groundwork for a dedicated render thread (phase 2, with progressive rendering): the job-queue
   interface is designed but not built in MVP — premature until the view layer exists.

Cancellation: `docul_cancel_render` is deferred to phase 2 (needs progressive render API to be
meaningful). MVP aborts by discarding results.

---

## 6. C ABI (`include/docul/docul.h`)

Principles: opaque pointers for handles, no C++ types, explicit create/destroy for everything,
stable numeric error codes, ABI versioning constant `DOCUL_ABI_VERSION`.

```c
#include "docul_types.h"

// engine
docul_engine*  docul_engine_create(void);
void           docul_engine_destroy(docul_engine*);          // also FPDF_DestroyLibrary when refcount hits 0
docul_result   docul_engine_get_version(char* buf, uint32_t buflen);

// documents
docul_document* docul_open_file(docul_engine*, const char* path_utf8, const char* password);
docul_document* docul_open_memory(docul_engine*, const void* data, size_t size, const char* password);
docul_result   docul_document_close(docul_document*);
docul_result   docul_get_page_count(docul_document*, int32_t* out);
docul_result   docul_get_page_size(docul_document*, int32_t index,
                                   float* out_w_pt, float* out_h_pt);

// rendering
docul_bitmap*  docul_render_page(docul_document*, const docul_render_params* params);
docul_bitmap*  docul_render_thumbnail(docul_document*, int32_t page_index,
                                       uint32_t max_edge_px, docul_pixel_format fmt);
docul_result   docul_bitmap_destroy(docul_bitmap*);

// pixel access — zero-copy, refcount-protected views (see §4.7)
docul_result   docul_bitmap_info(docul_bitmap*, docul_bitmap_info* out); // w,h,stride,fmt
docul_result   docul_bitmap_lock(docul_bitmap*, const docul_pixel_view** out);
               // view holds its own reference: safe even if the entry is evicted
               // or the handle destroyed while the view is open
docul_result   docul_view_release(const docul_pixel_view* view);
               // drops the view's reference; frees pixels only if it was the last owner

// cache control
docul_result   docul_cache_configure(docul_engine*, size_t bitmap_budget_bytes,
                                      uint32_t page_handle_capacity);
docul_result   docul_cache_clear(docul_engine*);
```

`docul_render_params`:
```c
typedef struct {
  int32_t  page_index;
  float    scale;              // px per point; ignored if use_target_size
  docul_bool use_target_size; // take width_px/height_px instead of scale
  int32_t  width_px, height_px;
  int32_t  rotation;           // 0/90/180/270 additional to page's intrinsic rotation
  uint32_t flags;             // DOCUL_RENDER_ANNOTATIONS, DOCUL_RENDER_LCD_TEXT, ...
  docul_pixel_format format;  // DOCUL_FMT_BGRA / DOCUL_FMT_RGBA
  docul_bool no_cache;
} docul_render_params;
```

Why a C ABI (not raw C++ classes) at the boundary:
- Kotlin can only talk to C (JNI); Swift prefers C imports; C++ mangling/ABI differences across
  compilers (NDK clang vs Xcode clang, libc++ versioning) make C++ classes fragile across the edge.
- C++ classes remain available for host-side tooling/tests and future C++ consumers (Phase 3 web/native).

---

## 7. Build System

- **CMake ≥ 3.24** + presets. C++20 (PDFium itself builds with C++20; keeps us aligned).
- `find_package(PDFium)` uses the `PDFiumConfig.cmake` shipped inside each fetched archive;
  our `FindPDFium.cmake` selects `third_party/pdfium/$<platform>/` based on
  `CMAKE_SYSTEM_NAME/PROCESSOR` or an explicit `-DDOCUL_PDFIUM_DIR=`.
- Targets:
  - `docul_core` — static lib (`src/`, used by tests and by both platform wrappers later).
  - `docul_c` — the same sources compiled with `DOCUL_BUILD_C_ABI` producing the C-ABI object
    (thin, links into the platform modules; effectively the same library, single artifact later).
  - `docul_tests` — GoogleTest via `FetchContent`, links `docul_core` + host PDFium.
  - `docul_bench` — optional benchmark target (first: hand-rolled micro-bench, no framework).
- `fetch-pdfium.sh`: takes a version file `cpp/third_party/pdfium.version`
  (`chromium/8152`) + `sha256` manifest; downloads per-platform `.tgz`; extracts to
  `third_party/pdfium/<platform>/`; verifies checksums; `--platform host|android|ios|all`.
  Deterministic, offline-friendly (skips when the dir exists and version matches).
- Warnings: `-Wall -Wextra -Wpedantic`, `DOCUL_WERROR` option (ON in CI).
- Sanitizers preset (ASan/UBSan) for the host test target — catches misuse of pdfium handles.

---

## 8. Testing Strategy

| Suite | What it proves | Notes |
| :--- | :--- | :--- |
| **Unit** (GoogleTest) | Document load (path/mem), page count/sizes, password failure mapping, cache LRU behavior, error mapping, RAII (ASan/UBSan; leak checking via LSan on Linux CI — unavailable on macOS) | Runs on host against `pdfium-mac-*` |
| **Golden images** | `render_page` determinism: fixture PDF → bitmap → PNG (via `stb_image_write.h`, vendored single header) → compare SHA-256 of pixels against committed `.sha` files | Tolerates stride differences by comparing tightly-packed pixels |
| **Malformed corpus** | Corrupt/truncated/random-bytes PDFs → clean `docul_error::format/file`, no crash | Loop over `tests/fixtures/corpus/` |
| **Concurrency smoke** | N threads hammering render/count/close on the same document — **plus the killer case**: readers holding locked views while other threads force LRU churn (rendering many distinct scale buckets to trigger evictions) and destroy handles under open views | Asserts no crash, no use-after-free, serialized access (ASan/TSan) |
| **Benchmarks** | Pages/sec for text page, vector-heavy page, image page; peak RSS | JSON output, tracked manually in phase 1 |

Fixtures to commit (all tiny, <50 KB): `empty.pdf`, `hello.pdf` (1 page), `multipage.pdf` (10 pp),
`encrypted.pdf` (user+owner pw), `corrupt/*.pdf`, `vector-heavy.pdf`, `landscape-rotated.pdf`.

CI (later phase, noted for completeness): GitHub Actions — host tests on macOS runner with
`fetch-pdfium.sh --platform host`; Android/iOS archives only fetched and smoke-linked, not run.

---

## 9. Implementation Phases

### Phase 0 — Scaffolding & binaries (foundation) ✅ done
- [x] Create `cpp/` tree from §3.1 (`include/`, `src/`, `tests/`, `scripts/`, `cmake/`).
- [x] `third_party/pdfium.version` pinning `chromium/8152` + SHA-256 manifest for: host macOS
      (arm64, x64), android (arm, arm64, x64, x86), ios (device-arm64, simulator-arm64, simulator-x64).
- [x] `fetch-pdfium.sh` with checksum verification; call it for `host`.
- [x] Root `CMakeLists.txt`, `FindPDFium.cmake`, presets; `add_subdirectory(tests)` skeleton.
- [x] Smoke: a `main()` that inits the library, loads a fixture, prints page count. **Exit criteria.**
      Status: hello.pdf → 1 page, multipage.pdf → 10 pages, corrupt.pdf → rejected
      (`FPDF_ERR_FORMAT`), all under CTest. Fixtures generated by `tests/fixtures/generate.py`
      (spec-correct minimal PDFs, deterministic corrupt corpus).

### Phase 1 — Core objects & errors ✅ done
- [x] `PdfiumGlobal` (refcounted init/destroy, recursive mutex, `PdfiumLock` RAII guard), `error.cpp` mapping.
- [x] `Document` (path + memory + password) with `Result<T>` semantics; `Page` RAII; metadata calls.
- [x] `PageCache` (per-document LRU, capacity-configurable, hit/miss/eviction stats).
- [x] Unit tests for all of the above + malformed corpus suite (6 suites, 36 GoogleTest cases).
- [x] Acceptance: load all fixtures, correct counts/sizes, correct password error, ASan/UBSan clean.
      Status: 40/40 CTest pass in debug, release and debug-asan; `encrypted.pdf` (RC4 40-bit
      standard security) independently verified with `pypdf`. LSan is unavailable on macOS —
      leak detection is a Linux-CI task (noted in §8).
- [x] Incidental fix worth remembering: PDFium must be **initialized before any call**, including
      failing ones. Loading before `FPDF_InitLibraryWithConfig` made `FPDF_LoadDocument`'s failure
      path touch uninitialized font globals and segfault (`CPDF_FontGlobals::Clear`). `Document`'s
      loader now retains the library first and balances on the failure path.

### Phase 2 — Rendering
- [x] `Renderer`: `RenderRequest`, scale/target-size math, safety clamps, white fill, render, flags.
- [x] `RenderedBitmap` + `BitmapPayload` refcounted ownership (§4.7): shared_ptr payload,
      custom deleter, dispose queue, per-bitmap view cap.
- [x] BGRA→RGBA conversion (outside the lock).
- [x] `Thumbnail` (embedded-first, render-fallback) with source tag.
- [x] `docul_render_page_region` (matrix+clip) — groundwork for zoom tiling.
- [x] Golden-image tests + first benchmark numbers.
- [x] Acceptance: golden hashes stable across runs; render a 595×842 pt page @2x under ~50 ms
      on an M-series host for a text page; thumbnails ≤15 ms embedded / one full render otherwise.
      Status: 81/81 tests pass in debug, release, and debug-asan. Release benchmark on the
      host reports `render_2x` median 0.210 ms / p95 0.237 ms and `thumbnail_256` median
      0.001 ms / p95 0.001 ms; ASan benchmark reports 0.723 ms / 1.079 ms and
      0.005 ms / 0.006 ms respectively. The render benchmark explicitly bypasses the
      bitmap cache so it measures PDFium rendering rather than cache hits.

### Phase 3 — Caches & memory hardening
- [x] `BitmapCache` (budget LRU, key incl. format/flags, scale bucketing, `no_cache` bypass)
      with eviction-forgets semantics and detached survival of pinned payloads (§4.7).
- [x] Metrics counters; C++ cache configure/clear API (C ABI remains Phase 4).
- [x] Memory budget enforcement test: render 50 unique sizes, assert tracked cache bytes stay
      within budget with views held; clear/evict while all pinned views remain readable.
- [x] Acceptance: cache hit path does not enter PDFium render (hit/miss counters);
      reader-vs-eviction stress (locked views + forced LRU churn + handle destroys under open
      views) passes under ASan.
      A native RSS assertion remains platform-specific; the cache byte counter is the portable
      host-side budget invariant.

### Phase 4 — C ABI & docs
- [x] `docul_types.h` + `docul.h` (§6), `c_abi.cpp` implementing it over the C++ core.
- [x] Handle-registry (detect double-free / use-after-close → `invalid_handle`).
- [x] C-ABI conformance tests (a small C test binary linking only `docul.h`).
- [x] `cpp/README.md` — how to build, how to fetch binaries, how to run tests, ABI rules.
- [x] Acceptance: C test binary passes under ASan; ABI header compiles standalone in C and C++ modes
      (`-std=c11` + `-x c` compile check in CI) — proving no accidental C++-isms leak.
      Status: 88/88 tests pass in debug, release, and debug-asan; public headers
      compile standalone as C11 and C++20.

### Phase 5 — platform integration
- [x] TypeScript package surface with typed `PdfView` props and native view events.
- [x] Expo Modules API module/view definitions for iOS and Android.
- [x] Swift UIKit zoomable PDF view wrapper and C ABI module map.
- [x] Kotlin Expo view plus JNI engine lifecycle bridge and Android CMake target.
- [x] Package, podspec, and platform registration metadata.
      Status: native wrappers and public `<PdfView>` scaffold are present; device
      rendering validation remains platform-CI work because this host has no
      Xcode/Android SDK.

### Phase 6 — advanced core
- [x] Text extraction and search through `fpdf_text.h`, exposed in C++ and C ABI.
- [x] Link enumeration with page rectangles, URI actions, and internal destinations.
- [x] Progressive rendering and cancellation (`fpdf_progressive.h`) with
      callback-driven C++ and C ABI entry points.
- [x] Advanced-core unit coverage for extraction, search validation, and links.
Progressive rendering (`fpdf_progressive.h`), linearized remote loading (`fpdf_dataavail.h`),
text extraction/search (`fpdf_text.h`), links (`fpdf_doc.h`), cancellation.

---

## 10. Risks and Mitigations

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| PDFium not thread-safe → crashes under concurrent calls | Critical | Global lock in exactly one place (`PdfiumLock`); lock-usage documented per method; TSan smoke test |
| `FPDF_GetLastError` is global+racy | Wrong error codes | Always read immediately after failure under the same lock hold |
| Prebuilt binaries vendor risk (bblanchon repo disappears/changes) | Medium | Pin exact version + SHA-256; archives can be mirrored into our own release assets; source-build route documented (upstream `build.sh -s`) |
| iOS App Store rejects `.dylib` | Release blocker | Ship `pdfium.framework` from the archive (present), later wrapped in an `.xcframework` |
| Memory blowup at high zoom | High | Size clamps, byte-budgeted bitmap cache, region rendering API from day one |
| Eviction frees a bitmap under a locked pixel view (use-after-free) | Critical crash | Refcounted `BitmapPayload` (§4.7): eviction only drops references; views keep memory alive; destroy only via dispose queue under the PDFium lock; ASan/TSan stress test for exactly this race |
| Unbounded pinning keeps memory alive forever | High (RSS leak) | Per-bitmap view cap (`too_many_views`), cache budget counts pinned bytes as detached, frequent dispose-queue drains |
| Embedded thumbnails stale/wrong colorspace | Low UX | Source tag + platform decides; fallback to real render |
| PDFium upgrades change render output (golden hashes break) | CI noise | Golden tests re-baseline deliberately with the pdfium version bump commit; hash files record the pdfium version |
| Android 16 KB page alignment | Store blocker from Nov 2025 targets | Already verified aligned in chromium/8152; keep in checklist for every pin bump |
| LGPL/AGPL third-party licenses inside pdfium build | Legal | `licenses/` directory ships with the archives; keep in npm package; confirm with a pass over `licenses/*` before first public release |

---

## 11. Definition of Done (Core MVP)

- All Phase 0–4 acceptance criteria green in CI (host).
- `cpp/` builds standalone with CMake against pinned, checksum-verified PDFium binaries.
- `docul.h` usable from plain C; error codes stable and documented inline.
- Golden image suite + malformed corpus + concurrency smoke passing under ASan/TSan.
- Benchmarks recorded for the fixture corpus (pages/sec, peak RSS).
- `cpp/README.md` documents build, test, and binary-refresh workflows.
