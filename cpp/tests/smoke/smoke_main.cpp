// smoke_main.cpp — Phase 0 exit-criteria check.
//
// Validates the entire Phase 0 chain before any docul code exists:
//   pinned PDFium fetched → CMake finds & links it → library initializes →
//   a fixture loads → metadata reads out.
//
// Usage: docul_smoke <fixture.pdf> <expected_page_count>
//   expected > 0  → load must succeed with exactly that many pages
//   expected == -1 → load must be rejected by PDFium (corpus case)
#include <fpdfview.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: %s <fixture.pdf> <expected_page_count|-1>\n", argv[0]);
    return 2;
  }
  const char* fixture = argv[1];
  const long expected = std::atol(argv[2]);

  FPDF_LIBRARY_CONFIG config;
  std::memset(&config, 0, sizeof(config));
  config.version = 2;  // m_pUserFontPaths / m_pIsolate / m_v8EmbedderSlot, all NULL
  FPDF_InitLibraryWithConfig(&config);

  int status = 0;
  FPDF_DOCUMENT doc = FPDF_LoadDocument(fixture, nullptr);
  if (!doc) {
    const unsigned long err = FPDF_GetLastError();
    if (expected == -1) {
      std::printf("smoke OK: %s rejected as expected (FPDF_GetLastError=%lu)\n", fixture, err);
    } else {
      std::fprintf(stderr, "smoke FAIL: %s failed to load (FPDF_GetLastError=%lu)\n", fixture, err);
      status = 1;
    }
  } else {
    const int pages = FPDF_GetPageCount(doc);
    double w = 0.0, h = 0.0;
    FPDF_GetPageSizeByIndex(doc, 0, &w, &h);
    if (expected == -1) {
      std::fprintf(stderr, "smoke FAIL: %s loaded, but rejection was expected\n", fixture);
      status = 1;
    } else if (pages != static_cast<int>(expected)) {
      std::fprintf(stderr, "smoke FAIL: %s has %d pages, expected %ld\n", fixture, pages, expected);
      status = 1;
    } else {
      std::printf("smoke OK: %s — %d pages, first page %.0f x %.0f pt\n", fixture, pages, w, h);
    }
    FPDF_CloseDocument(doc);
  }

  FPDF_DestroyLibrary();
  return status;
}
