#include "docul/document.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

#include <fpdf_thumbnail.h>
#include <fpdfview.h>

#include "bitmap_payload.hpp"
#include "document_impl.hpp"
#include "pdfium_global.hpp"

namespace docul {
namespace {

constexpr uint32_t kMaxThumbnailEdge = 8192;

}  // namespace

Result<Thumbnail> Document::render_thumbnail(int page_index,
                                             uint32_t max_edge_px,
                                             PixelFormat format) {
  if (!impl_) {
    return Result<Thumbnail>::failure(docul_error::invalid_handle,
                                      "render_thumbnail: document is not open");
  }
  if (max_edge_px == 0) {
    return Result<Thumbnail>::failure(
        docul_error::invalid_argument,
        "render_thumbnail: max_edge_px must be > 0");
  }
  if (format != PixelFormat::bgra && format != PixelFormat::rgba) {
    return Result<Thumbnail>::failure(
        docul_error::invalid_argument,
        "render_thumbnail: unknown pixel format");
  }

  // Fast path: the page's embedded /Thumb image (implementation-plan §4.5).
  PayloadPtr embedded;
  {
    PdfiumLock lock(impl_->global.mutex());
    auto loaded = impl_->get_page_locked(page_index);
    if (!loaded) {
      return Result<Thumbnail>::failure(loaded.error());
    }
    Page* page = loaded.value();
    FPDF_BITMAP thumbnail = FPDFPage_GetThumbnailAsBitmap(
        static_cast<FPDF_PAGE>(page->native_handle()));
    if (thumbnail != nullptr) {
      // Takes ownership of `thumbnail` and destroys it after copying to a
      // canonical BGRA buffer (the /Thumb image can be Gray/BGR/BGRx/BGRA).
      embedded = BitmapPayload::from_pdfium_copy_bgra(thumbnail);
    }
  }
  if (embedded) {
    Thumbnail thumbnail;
    thumbnail.source = ThumbnailSource::embedded;
    thumbnail.bitmap =
        RenderedBitmap(std::move(embedded), ThumbnailSource::embedded);
    if (format == PixelFormat::rgba) {
      auto converted = thumbnail.bitmap.to_rgba();
      if (!converted) {
        return Result<Thumbnail>::failure(converted.error());
      }
      thumbnail.bitmap = converted.take();
    }
    return Result<Thumbnail>::success(std::move(thumbnail));
  }

  // Fallback: render the page small. The longest side is `max_edge_px`
  // (clamped to the same safety bound as full renders).
  const int edge = static_cast<int>(
      std::min<uint32_t>(max_edge_px, kMaxThumbnailEdge));
  RenderRequest request = RenderRequest::for_target_size(page_index, edge, edge);
  request.format = PixelFormat::bgra;  // convert once, after the render lock
  auto rendered = render(request);
  if (!rendered) {
    return Result<Thumbnail>::failure(rendered.error());
  }
  Thumbnail thumbnail;
  thumbnail.source = ThumbnailSource::rendered;
  thumbnail.bitmap = std::move(rendered.value());
  if (format == PixelFormat::rgba) {
    auto converted = thumbnail.bitmap.to_rgba();
    if (!converted) {
      return Result<Thumbnail>::failure(converted.error());
    }
    thumbnail.bitmap = converted.take();
  }
  return Result<Thumbnail>::success(std::move(thumbnail));
}

}  // namespace docul
