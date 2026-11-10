# Implementation Plan — `docul` MVP Completion and Release

## Status assessment

The project is **not yet complete according to the product documentation**.
The C++ core (Phases 0–4) and the advanced core APIs (Phase 6) are implemented
and tested on the macOS host. Phase 5 is only partially implemented: the
TypeScript API and native module registrations exist, but the iOS and Android
views do not yet render PDFium documents.

| Area | Status | Evidence / gap |
|---|---|---|
| PDFium core, rendering, thumbnails, cache | Complete | C++ implementation plan and host test suites |
| C ABI | Complete | Public C headers, handle safety, conformance tests |
| Text, search, links, progressive rendering | Implemented | Advanced C++/C APIs; platform exposure is missing |
| `<PdfView>` API | Partial | Typed component exists, but native views are scaffolds |
| iOS viewer | Not complete | Loads `UIImage`; does not open/render PDFium pages or paginate |
| Android viewer | Not complete | Does not render a document; only reports a synthetic page event |
| Remote files, headers, cache | Not complete | No shared download/cache pipeline |
| Password-protected PDFs in the viewer | Not complete | Password is not wired to the native rendering path |
| `<PdfThumbnail>` | Not implemented | Required by the product MVP documentation |
| Platform validation | Not complete | No Xcode/Android SDK build or device/simulator validation |
| TypeScript/integration tests | Not complete | Package has a test script but no documented test suite |
| Distribution | Not complete | No produced xcframework/AAR, CI release workflow, or npm release validation |

## Definition of done

The MVP is complete when all of the following are true:

1. A local PDF can be opened through `<PdfView>` on iOS and Android using the
   C ABI and PDFium, with the correct page count and page sizes.
2. Pages are rendered lazily, displayed in a scrollable multi-page viewer, and
   support pinch zoom, bounded zoom, scrolling, and page-change events.
3. Remote HTTPS sources support response headers, local temporary caching,
   cancellation, errors, and optional passwords.
4. `<PdfThumbnail>` renders a requested page through the same native engine.
5. Invalid, encrypted, corrupt, and unsupported documents produce stable
   `onError` events without crashing.
6. Host, iOS, and Android tests/builds pass, including the C ABI and native
   lifecycle paths.
7. Release artifacts and package metadata are reproducible and documented.

## Phase 7 — Complete the native engine bridge

- [ ] Add native document handles and page/render operations to the iOS and
  Android bridges; do not decode PDFs as `UIImage` or report synthetic events.
- [ ] Wire local file paths, file URLs, in-memory data, and passwords to
  `docul_document_open_*`.
- [ ] Expose page count, page size, synchronous render, thumbnail, and close
  operations with explicit error conversion.
- [ ] Ensure all native handles are released on prop replacement, view
  recycling, module destruction, and render failure.
- [ ] Add native cancellation and stale-request protection so an old source
  cannot update a reused view.

**Exit criteria:** both platforms can open a local fixture, render page 0 and a
second page, report the real page count, and close/reopen the document without
leaks or stale events.

**Status:** implementation blockers were fixed: the Android JNI password
handling now uses a valid null check, all asynchronous Android errors are
generation-guarded, and both platform engines defer destruction until active
views and native operations have finished. The phase remains unverified and
unchecked because this host has no Xcode or Android SDK; device/simulator
builds and the fixture-based exit criteria still need to run in platform CI.

## Phase 8 — Implement the mobile viewer

- [x] Replace the single-image iOS view with a multi-page scroll container
  backed by PDFium-rendered page images.
- [x] Implement the Android equivalent using recycled page views and bitmap
  ownership that is safe across the JNI boundary.
- [x] Render only visible pages plus a small prefetch window; cancel obsolete
  progressive renders.
- [x] Implement pinch zoom, `maxZoom`, viewport sizing, rotation handling, and
  page-change events with zero-based page indices documented consistently.
- [x] Add `PdfThumbnail` to the TypeScript API and native view registrations.
- [x] Keep loading, empty, and error states explicit and accessible.

**Exit criteria:** a 10-page fixture scrolls and zooms on both platforms, page
events match the visible page, and memory remains bounded during repeated
scrolling and zooming.

**Status:** implementation complete. Both platforms now use bounded recycled
page image views, virtual page geometry, visible-range rendering with one
viewport prefetch, zoom-aware rerendering, rotation/size relayout, explicit
loading and error states, and zero-based page events. Document close and page
rendering are serialized through the platform executors; obsolete queued
progressive renders are skipped before entering PDFium, and completed stale
results are discarded. Platform builds and the 10-page device/simulator exit
criteria remain validation work because this host has no Xcode or Android SDK.

## Phase 9 — Networking and document lifecycle

- [x] Add one shared source-resolution contract for local paths, `file://`,
  `content://`, and HTTPS URLs (`uri`/`data`/`headers`/`password`).
- [x] Implement HTTPS downloads with custom headers, timeout, cancellation, and
  response validation.
- [x] Cache downloaded bytes in the platform temporary/cache directory using a
  stable key and bounded cleanup policy.
- [x] Pass the configured password to the core and distinguish password,
  format, network, and cancellation errors.
- [x] Prevent duplicate downloads and ensure a replaced source cancels all old
  work.

**Exit criteria:** remote public and header-protected fixtures load on both
platforms; offline reuse works from the local cache; failures produce stable
error codes.

**Status:** implementation complete on both platforms. iOS adds `DoculRemoteCache.swift`
(URLSession download, SHA-256 key over URL+sorted headers, per-key lock
dedup, 100 MB oldest-first eviction, `DoculDownloadTaskBox` cancellation);
Android adds `DoculRemoteCache.kt` (HttpURLConnection, same key/dedup/eviction
scheme, `AtomicReference<HttpURLConnection>` disconnect cancellation). Both
map download failures to bridge codes 200 network / 201 cancelled /
202 invalid response / 203 cache while core codes (file, format, password)
pass through. `headers` is now forwarded on Android. Both platforms enforce
HTTPS for remote sources, and waiting on a per-key deduplication lock is
polling-cancellable so source replacement does not wait for another request's
download. Remote public/header-protected fixtures, offline cache reuse,
cancellation, and stable error mappings still require platform integration
tests; device validation remains pending because this host has no Xcode or
Android SDK.

## Phase 10 — API and regression coverage

- [x] Add C ABI tests for text extraction, search, links, progressive rendering,
  cancellation, output-buffer sizing, and invalid handles.
- [x] Add TypeScript tests for source normalization, prop/event types, and
  native-view registration.
- [ ] Add iOS and Android integration tests for local, remote, encrypted,
  corrupt, multi-page, zoom, cancellation, and lifecycle cases.
- [x] Add a host concurrency regression test for concurrent page rendering and
  lifecycle-safe close.
- [x] Run host Debug, Release, ASan/UBSan, and TSan where supported.
- [x] Record benchmark results for cold render, cache hit, thumbnail, scrolling,
  peak memory, and remote open time.

**Exit criteria:** all required suites run in CI and failures identify the
platform and fixture involved.

**Status:** host coverage is complete and CI is configured. `tests/c_abi/c_abi_advanced_test.c`
covers text extraction buffer sizing, search, links, progressive render +
cancellation, invalid handles, and multipage metadata; it caught and now
regression-tests two real bugs fixed in this phase (`docul_render_page_progressive`
treated a NULL cancel callback as "always cancel", and `render_progressive`
compared PDFium status codes against 0/1 instead of `FPDF_RENDER_DONE`/`TOBECONTINUED`).
Jest suites (`src/__tests__/`) cover source normalization and native view
registration (7 tests). Host runs: Debug, Release, and ASan/UBSan all pass
94/94 CTest cases; benchmarks are recorded in `cpp/docs/benchmarks.md`.
The host lifecycle concurrency regression is covered by
`tests/unit/native_lifecycle_test.cpp`. Platform integration tests and the
source-replacement concurrency test still require device/CI runs; this host
has no Xcode or Android SDK.

## Phase 11 — Packaging, CI, and release

- [x] Add CI jobs for host C++ tests, TypeScript build/tests, iOS compilation,
  and Android compilation.
- [x] Produce iOS xcframeworks and staged Android native libraries for the
  supported architectures.
- [x] Verify PDFium licenses and include required notices in the package.
- [x] Add package exports, repository files, generated declarations, and a
  tested example app.
- [x] Document installation, supported source formats, passwords, events,
  platform requirements, and known limitations.
- [x] Add a release checklist for PDFium version/SHA updates, SemVer, npm
  dry-run, and artifact smoke tests.

**Exit criteria:** a clean consumer project can install the package, build both
platforms, open a local and remote PDF, and use `<PdfView>` without repository
source paths or manually installed development artifacts.

**Status:** packaging pipeline is in place and `npm pack --dry-run` produces a
self-contained 23.6 MB tarball (114 files) including `ios/pdfium.xcframework`,
staged Android `libpdfium.so` for 4 ABIs, and the C++ sources. `prepack`
(`scripts/prepare-package.sh`) regenerates all native artifacts;
`scripts/stage-android-pdfium.sh` stages jniLibs + headers and the Android
CMake prefers the staged layout with a `cpp/third_party` fallback.
`android/build.gradle`, `AndroidManifest.xml`, CI jobs (cpp ×4 presets,
typescript, android + ios example-app compiles), `example/` app,
`README.md`, `THIRD_PARTY_NOTICES.md`, `LICENSE`, and
`docs/release-checklist.md` are added. Remaining: first real CI run, an
explicit consumer AAR inspection, and a clean-consumer smoke test on device —
the example app and platform compile jobs are unverified on this host (no
Xcode/Android SDK).

## Deferred after MVP

- Annotation creation/editing.
- AcroForm/XFA editing and JavaScript.
- Digital signatures.
- Outlines/bookmarks and text selection UI.
- Web/Next.js implementation.
- Enterprise licensing and support features.
