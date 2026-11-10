#include "docul/document.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>

#include <fpdfview.h>

#include "bitmap_payload.hpp"
#include "bitmap_cache.hpp"
#include "document_impl.hpp"
#include "pdfium_global.hpp"

namespace docul {
namespace {

// Safety clamps (implementation-plan §4.4): a caller can request an absurd
// zoom; we never allocate beyond these bounds. The returned bitmap reports the
// size actually produced.
constexpr int kMaxSidePx = 8192;
constexpr int64_t kMaxPixels = 16'000'000;
constexpr uint32_t kWhite = 0xFFFFFFFF;

// Additional rotation is expressed in degrees by the public API; PDFium's
// FPDF_RenderPageBitmap takes quarter turns (0..3, clockwise).
Result<int> to_quarter_turns(int degrees) {
  if (degrees % 90 != 0) {
    return Result<int>::failure(docul_error::invalid_argument,
                                "rotation must be a multiple of 90 degrees, got " +
                                    std::to_string(degrees));
  }
  int quarter = (degrees / 90) % 4;
  if (quarter < 0) {
    quarter += 4;
  }
  return Result<int>::success(quarter);
}

int pdfium_flags(uint32_t flags) {
  // Byte order is controlled by PixelFormat; never let the caller flip it
  // underneath the payload (that would silently change the pixel layout).
  return static_cast<int>(flags & ~render_flags::reverse_byte_order);
}

struct OutputDims {
  int width = 0;
  int height = 0;
};

int scale_bucket(double scale) {
  return static_cast<int>(std::llround(scale * 10.0));
}

// Converts a requested scale into integer pixel dimensions, applying the
// safety clamps. `scale` in the result is the scale actually used.
Result<OutputDims> output_dims_for(float base_w, float base_h, double scale) {
  if (!(scale > 0.0) || !std::isfinite(scale)) {
    return Result<OutputDims>::failure(docul_error::invalid_argument,
                                       "scale must be finite and > 0");
  }
  double w = std::round(static_cast<double>(base_w) * scale);
  double h = std::round(static_cast<double>(base_h) * scale);
  if (!std::isfinite(w) || !std::isfinite(h) || w <= 0.0 || h <= 0.0) {
    return Result<OutputDims>::failure(docul_error::invalid_argument,
                                       "requested size is degenerate");
  }

  double factor = 1.0;
  if (w > kMaxSidePx) {
    factor = std::min(factor, static_cast<double>(kMaxSidePx) / w);
  }
  if (h > kMaxSidePx) {
    factor = std::min(factor, static_cast<double>(kMaxSidePx) / h);
  }
  const double pixels = w * h;
  if (pixels > static_cast<double>(kMaxPixels)) {
    factor = std::min(factor,
                      std::sqrt(static_cast<double>(kMaxPixels) / pixels));
  }

  const int out_w =
      std::max(1, static_cast<int>(std::floor(w * factor + 0.5)));
  const int out_h =
      std::max(1, static_cast<int>(std::floor(h * factor + 0.5)));
  // Rounding can nudge the product just over the cap; enforce the hard limits.
  const int capped_w = std::min(out_w, kMaxSidePx);
  const int capped_h = std::min(
      {out_h, kMaxSidePx, static_cast<int>(kMaxPixels / capped_w)});
  return Result<OutputDims>::success(
      OutputDims{std::max(1, capped_w), std::max(1, capped_h)});
}

// Fits the page into a target box while preserving aspect ratio. If only one
// dimension is given, the other follows from the page aspect ratio.
double scale_for_target(float base_w, float base_h, int target_w,
                        int target_h) {
  const double sx =
      target_w > 0 ? static_cast<double>(target_w) / base_w : INFINITY;
  const double sy =
      target_h > 0 ? static_cast<double>(target_h) / base_h : INFINITY;
  return std::min(sx, sy);
}

struct RegionDims {
  int out_w = 0;
  int out_h = 0;
  int start_x = 0;  // negative offset of the region inside the page canvas
  int start_y = 0;
  int full_w = 0;  // full rotated page size at the same scale
  int full_h = 0;
};

// Computes the tile geometry. The region is given in display points of the
// *rotated* page (origin top-left, y down). Pixel bounds are snapped to the
// same grid a full-page render would use, so a region equals a crop of the
// full render (modulo clip-edge antialiasing).
Result<RegionDims> region_dims(float base_w, float base_h, float left,
                               float top, float right, float bottom,
                               double scale) {
  if (!(scale > 0.0) || !std::isfinite(scale)) {
    return Result<RegionDims>::failure(docul_error::invalid_argument,
                                       "scale must be finite and > 0");
  }

  double requested_w = std::round(static_cast<double>(right - left) * scale);
  double requested_h = std::round(static_cast<double>(bottom - top) * scale);
  if (!std::isfinite(requested_w) || !std::isfinite(requested_h) ||
      requested_w < 1.0 || requested_h < 1.0) {
    return Result<RegionDims>::failure(docul_error::invalid_argument,
                                       "requested region is degenerate");
  }

  double factor = 1.0;
  if (requested_w > kMaxSidePx) {
    factor = std::min(factor, static_cast<double>(kMaxSidePx) / requested_w);
  }
  if (requested_h > kMaxSidePx) {
    factor = std::min(factor, static_cast<double>(kMaxSidePx) / requested_h);
  }
  const double pixels = requested_w * requested_h;
  if (pixels > static_cast<double>(kMaxPixels)) {
    factor = std::min(factor,
                      std::sqrt(static_cast<double>(kMaxPixels) / pixels));
  }
  // Keep the virtual page canvas within int range for extreme scales (the
  // output bitmap is already bounded above; this guards the tile offsets).
  const double max_extent = std::max(static_cast<double>(base_w),
                                     static_cast<double>(base_h));
  constexpr double kMaxCanvasExtent = 1.0e7;
  if (max_extent * scale * factor > kMaxCanvasExtent) {
    factor = std::min(factor, kMaxCanvasExtent / (max_extent * scale));
  }

  const double final_scale = scale * factor;
  const int px_left =
      static_cast<int>(std::llround(static_cast<double>(left) * final_scale));
  const int px_top =
      static_cast<int>(std::llround(static_cast<double>(top) * final_scale));
  const int px_right = static_cast<int>(
      std::llround(static_cast<double>(right) * final_scale));
  const int px_bottom = static_cast<int>(
      std::llround(static_cast<double>(bottom) * final_scale));

  RegionDims dims;
  dims.start_x = -px_left;
  dims.start_y = -px_top;
  const int snapped_w = std::max(1, px_right - px_left);
  const int snapped_h = std::max(1, px_bottom - px_top);
  dims.out_w = std::min(snapped_w, kMaxSidePx);
  dims.out_h = std::min(
      {snapped_h, kMaxSidePx, static_cast<int>(kMaxPixels / dims.out_w)});
  dims.full_w =
      std::max(1, static_cast<int>(std::llround(
                      static_cast<double>(base_w) * final_scale)));
  dims.full_h =
      std::max(1, static_cast<int>(std::llround(
                      static_cast<double>(base_h) * final_scale)));
  return Result<RegionDims>::success(dims);
}

// Creates the BGRA bitmap, paints the white background and renders. Caller
// must hold the PDFium lock. Returns a payload owning the FPDF_BITMAP.
PayloadPtr render_bitmap_locked(Page* page, int out_w, int out_h, int start_x,
                                int start_y, int full_w, int full_h,
                                int quarter_turns, uint32_t flags) {
  FPDF_BITMAP bitmap =
      FPDFBitmap_CreateEx(out_w, out_h, FPDFBitmap_BGRA, nullptr, 0);
  if (bitmap == nullptr) {
    return nullptr;
  }
  if (!FPDFBitmap_FillRect(bitmap, 0, 0, out_w, out_h, kWhite)) {
    FPDFBitmap_Destroy(bitmap);
    return nullptr;
  }
  FPDF_RenderPageBitmap(bitmap,
                        static_cast<FPDF_PAGE>(page->native_handle()), start_x,
                        start_y, full_w, full_h, quarter_turns,
                        pdfium_flags(flags));
  return BitmapPayload::from_pdfium_owned(bitmap);
}

}  // namespace

Result<RenderedBitmap> Document::render(const RenderRequest& request) {
  if (!impl_) {
    return Result<RenderedBitmap>::failure(docul_error::invalid_handle,
                                           "render: document is not open");
  }
  if (request.format != PixelFormat::bgra &&
      request.format != PixelFormat::rgba) {
    return Result<RenderedBitmap>::failure(docul_error::invalid_argument,
                                           "render: unknown pixel format");
  }
  auto quarter = to_quarter_turns(request.rotation);
  if (!quarter) {
    return Result<RenderedBitmap>::failure(quarter.error());
  }
  if (request.use_target_size) {
    if (request.width_px <= 0 && request.height_px <= 0) {
      return Result<RenderedBitmap>::failure(
          docul_error::invalid_argument,
          "render: target size requires width_px or height_px");
    }
  } else if (!(request.scale > 0.0f) || !std::isfinite(request.scale)) {
    return Result<RenderedBitmap>::failure(
        docul_error::invalid_argument, "render: scale must be finite and > 0");
  }

  BitmapCacheKey cache_key;
  bool cacheable = !request.no_cache;
  if (cacheable) {
    auto size = page_size_points(request.page_index);
    if (!size) {
      return Result<RenderedBitmap>::failure(size.error());
    }
    const auto quarter_for_key = quarter.value();
    const float base_w = (quarter_for_key % 2) != 0 ? size.value().height
                                                    : size.value().width;
    const float base_h = (quarter_for_key % 2) != 0 ? size.value().width
                                                    : size.value().height;
    const double scale =
        request.use_target_size
            ? scale_for_target(base_w, base_h, request.width_px,
                               request.height_px)
            : static_cast<double>(request.scale);
    auto dims = output_dims_for(base_w, base_h, scale);
    if (!dims) {
      return Result<RenderedBitmap>::failure(dims.error());
    }
    cache_key = BitmapCacheKey{request.page_index,
                               dims.value().width,
                               dims.value().height,
                               scale_bucket(scale),
                               request.rotation,
                               static_cast<uint32_t>(pdfium_flags(request.flags)),
                               request.format};
    if (PayloadPtr cached = impl_->bitmaps->find(cache_key)) {
      return Result<RenderedBitmap>::success(
          RenderedBitmap(std::move(cached), ThumbnailSource::rendered));
    }
  }

  PayloadPtr payload;
  {
    PdfiumLock lock(impl_->global.mutex());
    auto loaded = impl_->get_page_locked(request.page_index);
    if (!loaded) {
      return Result<RenderedBitmap>::failure(loaded.error());
    }
    Page* page = loaded.value();

    const float page_w = page->width_points();    // intrinsic rotation applied
    const float page_h = page->height_points();
    if (!(page_w > 0.0f) || !(page_h > 0.0f)) {
      return Result<RenderedBitmap>::failure(docul_error::page,
                                             "render: page has no area");
    }
    const bool swap = (quarter.value() % 2) != 0;
    const float base_w = swap ? page_h : page_w;
    const float base_h = swap ? page_w : page_h;

    const double scale =
        request.use_target_size
            ? scale_for_target(base_w, base_h, request.width_px,
                               request.height_px)
            : static_cast<double>(request.scale);
    auto dims = output_dims_for(base_w, base_h, scale);
    if (!dims) {
      return Result<RenderedBitmap>::failure(dims.error());
    }

    payload = render_bitmap_locked(page, dims.value().width, dims.value().height, 0, 0,
                                   dims.value().width, dims.value().height, quarter.value(),
                                   request.flags);
  }

  if (!payload) {
    return Result<RenderedBitmap>::failure(
        docul_error::out_of_memory, "render: could not allocate the bitmap");
  }
  RenderedBitmap bitmap(std::move(payload), ThumbnailSource::rendered);
  if (request.format == PixelFormat::rgba) {
    auto converted = bitmap.to_rgba();
    if (!converted) {
      return converted;
    }
    bitmap = converted.take();
  }
  if (cacheable) {
    impl_->bitmaps->insert(cache_key, bitmap.payload_);
    DisposeQueue::instance().drain();
  }
  return Result<RenderedBitmap>::success(std::move(bitmap));
}

Result<RenderedBitmap> Document::render_region(const RegionRequest& request) {
  if (!impl_) {
    return Result<RenderedBitmap>::failure(docul_error::invalid_handle,
                                           "render_region: document is not open");
  }
  if (request.format != PixelFormat::bgra &&
      request.format != PixelFormat::rgba) {
    return Result<RenderedBitmap>::failure(
        docul_error::invalid_argument, "render_region: unknown pixel format");
  }
  auto quarter = to_quarter_turns(request.rotation);
  if (!quarter) {
    return Result<RenderedBitmap>::failure(quarter.error());
  }
  if (!(request.scale > 0.0f) || !std::isfinite(request.scale)) {
    return Result<RenderedBitmap>::failure(
        docul_error::invalid_argument,
        "render_region: scale must be finite and > 0");
  }

  const RegionF& region = request.region;
  if (!std::isfinite(region.left) || !std::isfinite(region.top) ||
      !std::isfinite(region.right) || !std::isfinite(region.bottom)) {
    return Result<RenderedBitmap>::failure(
        docul_error::invalid_argument, "render_region: region is not finite");
  }
  if (region.right <= region.left || region.bottom <= region.top) {
    return Result<RenderedBitmap>::failure(docul_error::invalid_argument,
                                           "render_region: region is empty");
  }

  PayloadPtr payload;
  {
    PdfiumLock lock(impl_->global.mutex());
    auto loaded = impl_->get_page_locked(request.page_index);
    if (!loaded) {
      return Result<RenderedBitmap>::failure(loaded.error());
    }
    Page* page = loaded.value();

    const float page_w = page->width_points();
    const float page_h = page->height_points();
    if (!(page_w > 0.0f) || !(page_h > 0.0f)) {
      return Result<RenderedBitmap>::failure(
          docul_error::page, "render_region: page has no area");
    }
    const bool swap = (quarter.value() % 2) != 0;
    const float base_w = swap ? page_h : page_w;
    const float base_h = swap ? page_w : page_h;

    // Clamp the requested region to the rotated page rectangle; over-scroll
    // from a view layer should not be an error, but a fully outside region is.
    const float left = std::max(region.left, 0.0f);
    const float top = std::max(region.top, 0.0f);
    const float right = std::min(region.right, base_w);
    const float bottom = std::min(region.bottom, base_h);
    if (right <= left || bottom <= top) {
      return Result<RenderedBitmap>::failure(
          docul_error::invalid_argument,
          "render_region: region does not intersect the page");
    }

    auto dims = region_dims(base_w, base_h, left, top, right, bottom,
                            static_cast<double>(request.scale));
    if (!dims) {
      return Result<RenderedBitmap>::failure(dims.error());
    }

    payload = render_bitmap_locked(page, dims.value().out_w, dims.value().out_h,
                                   dims.value().start_x, dims.value().start_y, dims.value().full_w,
                                   dims.value().full_h, quarter.value(), request.flags);
  }

  if (!payload) {
    return Result<RenderedBitmap>::failure(
        docul_error::out_of_memory,
        "render_region: could not allocate the bitmap");
  }
  RenderedBitmap bitmap(std::move(payload), ThumbnailSource::rendered);
  if (request.format == PixelFormat::rgba) {
    return bitmap.to_rgba();
  }
  return Result<RenderedBitmap>::success(std::move(bitmap));
}

}  // namespace docul
