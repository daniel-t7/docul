// document_impl.hpp — internal state of an open Document.
//
// Public headers only forward-declare `DocumentImpl` (pimpl). The renderer and
// thumbnail code need the real definition, so it lives here instead of inside
// document.cpp.
//
// Ownership order matters (implementation-plan §4.2): cached pages are closed
// first, then the FPDF_DOCUMENT, then the global library reference is dropped.
// `memory_buffer` is declared before `doc` so that it outlives the document
// handle (FPDF_LoadMemDocument64 borrows the buffer).
#ifndef DOCUL_SRC_DOCUMENT_IMPL_HPP_
#define DOCUL_SRC_DOCUMENT_IMPL_HPP_

#include <cstdint>
#include <memory>
#include <vector>

#include "docul/page.hpp"
#include "bitmap_cache.hpp"
#include "page_cache.hpp"
#include "pdfium_global.hpp"

namespace docul {

struct DocumentImpl {
  explicit DocumentImpl(PdfiumGlobal& g) : global(g) {}
  ~DocumentImpl();

  DocumentImpl(const DocumentImpl&) = delete;
  DocumentImpl& operator=(const DocumentImpl&) = delete;

  // Bounds-checks `index` and serves the page from the LRU cache. The caller
  // MUST hold the PDFium lock (all cache mutations require it).
  Result<Page*> get_page_locked(int index);

  PdfiumGlobal& global;

  std::vector<uint8_t> memory_buffer;  // alive while `doc` is open
  void* doc = nullptr;                 // FPDF_DOCUMENT handle
  std::unique_ptr<PageCache> pages;
  std::unique_ptr<BitmapCache> bitmaps;
};

}  // namespace docul

#endif  // DOCUL_SRC_DOCUMENT_IMPL_HPP_
