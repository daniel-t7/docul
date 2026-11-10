#include "pdfium_global.hpp"

#include <fpdfview.h>

namespace docul {

PdfiumGlobal& PdfiumGlobal::instance() {
  static PdfiumGlobal global;
  return global;
}

void PdfiumGlobal::retain_locked() {
  if (++refs_ == 1) {
    // FPDF_InitLibraryWithConfig is itself guarded against double-init
    // (g_bLibraryInitialized), so a stray extra call is harmless.
    FPDF_LIBRARY_CONFIG config;
    config.version = 2;
    config.m_pUserFontPaths = nullptr;
    config.m_pIsolate = nullptr;   // no V8 in our pinned build
    config.m_v8EmbedderSlot = 0;
    FPDF_InitLibraryWithConfig(&config);
  }
}

void PdfiumGlobal::release_locked() {
  if (refs_ == 0) {
    return;  // unbalanced release — ignore defensively
  }
  if (--refs_ == 0) {
    FPDF_DestroyLibrary();
  }
}

}  // namespace docul
