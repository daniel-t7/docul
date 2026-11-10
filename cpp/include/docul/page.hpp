// page.hpp — RAII wrapper around one loaded PDF page.
//
// Pages are never constructed directly: Document::page(index) serves them
// from the per-document PageCache (LRU). The returned pointer is *borrowed*
// from the cache — use it while you hold the PDFium lock (all cache
// mutations, including eviction, happen under that lock, so a page being
// used cannot be evicted concurrently; see implementation-plan §4.3/§4.6).
//
// The class is pimpl'd so that public headers do not pull in PDFium types.
#ifndef DOCUL_PAGE_HPP_
#define DOCUL_PAGE_HPP_

#include <cstdint>
#include <memory>

#include "docul/error.hpp"

namespace docul {

struct RectF {
  float left;
  float top;
  float right;
  float bottom;
};

struct SizeF {
  float width;
  float height;
};

class Page {
 public:
  Page(Page&&) noexcept;
  Page(const Page&) = delete;
  Page& operator=(const Page&) = delete;
  Page& operator=(Page&&) = delete;
  ~Page();  // FPDF_ClosePage under the global PDFium lock

  // Zero-based page index within the owning document.
  int index() const;

  // Page dimensions in PDF points (1 pt = 1/72"). Reflect the page's
  // intrinsic rotation.
  float width_points() const;
  float height_points() const;

  // MediaBox ∩ CropBox in page coordinates. Origin is bottom-left.
  Result<RectF> bounding_box() const;

  // Intrinsic rotation: 0 / 90 / 180 / 270 (degrees clockwise).
  Result<int> rotation_degrees() const;

  // Raw FPDF_PAGE handle. Internal: used by the renderer/thumbnail code and
  // valid only while the page is alive and the PDFium lock is held.
  void* native_handle() const;

 private:
  // Internal: only Document's page loader constructs pages. Public because
  // the loader is a lambda (cannot be listed as a friend) — the constructor
  // requires a raw PDFium page handle and must not be called by consumers.
 public:
  Page(int index, void* pdfium_page);

  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace docul

#endif  // DOCUL_PAGE_HPP_
