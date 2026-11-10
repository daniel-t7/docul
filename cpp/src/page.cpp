#include "docul/page.hpp"

#include <utility>

#include <fpdf_edit.h>
#include <fpdfview.h>

#include "pdfium_global.hpp"

namespace docul {

struct Page::Impl {
  Impl(int idx, void* page) : index(idx), pdfium_page(page) {}
  int index;
  void* pdfium_page;  // FPDF_PAGE; owned — released in ~Page
};

Page::Page(int index, void* pdfium_page)
    : impl_(std::make_unique<Impl>(index, pdfium_page)) {}

Page::Page(Page&&) noexcept = default;

Page::~Page() {
  if (impl_ && impl_->pdfium_page) {
    PdfiumGlobal& global = PdfiumGlobal::instance();
    PdfiumLock lock(global.mutex());
    FPDF_ClosePage(reinterpret_cast<FPDF_PAGE>(impl_->pdfium_page));
    impl_->pdfium_page = nullptr;
  }
}

int Page::index() const { return impl_->index; }

float Page::width_points() const {
  PdfiumLock lock(PdfiumGlobal::instance().mutex());
  return FPDF_GetPageWidthF(reinterpret_cast<FPDF_PAGE>(impl_->pdfium_page));
}

float Page::height_points() const {
  PdfiumLock lock(PdfiumGlobal::instance().mutex());
  return FPDF_GetPageHeightF(reinterpret_cast<FPDF_PAGE>(impl_->pdfium_page));
}

Result<RectF> Page::bounding_box() const {
  PdfiumLock lock(PdfiumGlobal::instance().mutex());
  FS_RECTF rect;
  if (!FPDF_GetPageBoundingBox(reinterpret_cast<FPDF_PAGE>(impl_->pdfium_page), &rect)) {
    return Result<RectF>::failure(docul_error::page, "FPDF_GetPageBoundingBox failed");
  }
  return Result<RectF>::success(RectF{rect.left, rect.top, rect.right, rect.bottom});
}

Result<int> Page::rotation_degrees() const {
  PdfiumLock lock(PdfiumGlobal::instance().mutex());
  const int rotation = FPDFPage_GetRotation(reinterpret_cast<FPDF_PAGE>(impl_->pdfium_page));
  if (rotation < 0) {
    return Result<int>::failure(docul_error::page, "FPDFPage_GetRotation failed");
  }
  // PDFium returns 0..3 quarter-turns clockwise.
  return Result<int>::success(rotation * 90);
}

void* Page::native_handle() const { return impl_ ? impl_->pdfium_page : nullptr; }

}  // namespace docul
