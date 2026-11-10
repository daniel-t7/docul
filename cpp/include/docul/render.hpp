// render.hpp — rendering API: requests, zero-copy bitmap handles, thumbnails.
//
// Rendering pipeline (implementation-plan §4.4):
//   geometry -> FPDFBitmap_CreateEx(BGRA) -> white fill -> FPDF_RenderPageBitmap
//   -> RenderedBitmap (refcounted payload, §4.7).
//
// The returned bitmap owns its pixels through a shared payload. Pixel access
// goes through `PixelView` (RAII): a view keeps the payload alive, so it is
// safe to read while the bitmap handle is destroyed or a cache evicts the
// entry on another thread. Views do NOT need the PDFium lock — they are plain
// memory reads on refcount-protected storage.
#ifndef DOCUL_RENDER_HPP_
#define DOCUL_RENDER_HPP_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "docul/error.hpp"

namespace docul {

class Document;

class BitmapPayload;  // internal, defined in src/bitmap_payload.hpp

enum class PixelFormat : int32_t {
  bgra = 0,  // native PDFium output (4 bytes/pixel)
  rgba = 1,  // Android-friendly byte order (converted off the PDFium lock)
};

enum class ThumbnailSource : int32_t {
  rendered = 0,  // produced by rendering the page at a small scale
  embedded = 1,  // page's /Thumb image (may be stale/low quality)
};

// Mirrors PDFium's FPDF_* rendering flags (values are intentionally identical
// so the C ABI can pass them through).
namespace render_flags {
inline constexpr uint32_t annotations = 0x01;
inline constexpr uint32_t lcd_text = 0x02;
inline constexpr uint32_t grayscale = 0x08;
inline constexpr uint32_t reverse_byte_order = 0x10;
inline constexpr uint32_t no_smooth_text = 0x1000;
inline constexpr uint32_t no_smooth_image = 0x2000;
inline constexpr uint32_t no_smooth_path = 0x4000;
inline constexpr uint32_t defaults = annotations;
}  // namespace render_flags

// Page rendering request. Either `scale` (px per PDF point) or a target size
// (`use_target_size`) selects the output dimensions. A target size is a box:
// the page is fitted inside it preserving aspect ratio, so if only one target
// dimension is non-zero the other is derived from the page aspect ratio.
struct RenderRequest {
  int page_index = 0;
  float scale = 1.0f;
  bool use_target_size = false;
  int width_px = 0;
  int height_px = 0;
  int rotation = 0;  // additional clockwise rotation: 0/90/180/270
  uint32_t flags = render_flags::defaults;
  PixelFormat format = PixelFormat::bgra;
  bool no_cache = false;  // Phase 3: bypass the bitmap cache

  static RenderRequest for_scale(int page_index, float scale) {
    RenderRequest request;
    request.page_index = page_index;
    request.scale = scale;
    return request;
  }

  static RenderRequest for_target_size(int page_index, int width_px,
                                       int height_px) {
    RenderRequest request;
    request.page_index = page_index;
    request.use_target_size = true;
    request.width_px = width_px;
    request.height_px = height_px;
    return request;
  }
};

class RenderedBitmap;
Result<RenderedBitmap> render_progressive(
    Document&, const RenderRequest&, const std::function<bool()>&);

// Region in **display points**: origin top-left, y down. The coordinate space
// is the one produced by the request's additional `rotation`: for odd quarter
// turns the page dimensions are swapped, exactly like a full render. The
// rectangle is clamped to the page; a region that does not intersect it is an
// `invalid_argument` error.
struct RegionF {
  float left = 0.0f;
  float top = 0.0f;
  float right = 0.0f;
  float bottom = 0.0f;
};

// Zoom/tile rendering request (groundwork for the view layer, §4.4).
struct RegionRequest {
  int page_index = 0;
  RegionF region;
  float scale = 1.0f;
  int rotation = 0;  // additional clockwise rotation: 0/90/180/270
  uint32_t flags = render_flags::defaults;
  PixelFormat format = PixelFormat::bgra;
};

// RAII zero-copy pixel view. Holds its own payload reference, so the pixels
// stay valid until the view is destroyed — even if the bitmap handle is gone
// and the cache entry was evicted (§4.7).
class PixelView {
 public:
  PixelView(PixelView&& other) noexcept;
  PixelView& operator=(PixelView&& other) noexcept;
  PixelView(const PixelView&) = delete;
  PixelView& operator=(const PixelView&) = delete;
  ~PixelView();

  const uint8_t* data() const;
  int width() const;
  int height() const;
  int stride() const;  // bytes per row
  PixelFormat format() const;
  size_t byte_size() const;  // stride * height

 private:
  friend class RenderedBitmap;
  explicit PixelView(std::shared_ptr<BitmapPayload> payload);

  std::shared_ptr<BitmapPayload> payload_;
};

// Immutable rendered bitmap handle. Cheap to copy (shared payload).
class RenderedBitmap {
 public:
  RenderedBitmap() = default;
  RenderedBitmap(const RenderedBitmap&) = default;
  RenderedBitmap& operator=(const RenderedBitmap&) = default;
  RenderedBitmap(RenderedBitmap&&) noexcept = default;
  RenderedBitmap& operator=(RenderedBitmap&&) noexcept = default;
  ~RenderedBitmap();

  bool valid() const { return payload_ != nullptr; }
  int width() const;
  int height() const;
  int stride() const;
  PixelFormat format() const;
  ThumbnailSource source() const { return source_; }
  size_t byte_size() const;  // stride * height

  // Opens a zero-copy read view. Fails with `too_many_views` when the
  // per-bitmap view cap is reached (bounds pinned memory, §4.7).
  Result<PixelView> lock() const;

  // Returns an RGBA copy (no-op handle if already RGBA). The swizzle is a
  // pure-memory pass and runs without the PDFium lock.
  Result<RenderedBitmap> to_rgba() const;

  // Tightly packed copy of the pixels (stride == width * 4). Intended for
  // tests, golden hashing and platform layers that need an owned buffer.
  std::vector<uint8_t> copy_pixels() const;

 private:
  friend class Document;
  friend Result<RenderedBitmap> render_progressive(
      Document&, const RenderRequest&, const std::function<bool()>&);
  RenderedBitmap(std::shared_ptr<BitmapPayload> payload, ThumbnailSource source);

  std::shared_ptr<BitmapPayload> payload_;
  ThumbnailSource source_ = ThumbnailSource::rendered;
};

struct Thumbnail {
  RenderedBitmap bitmap;
  ThumbnailSource source = ThumbnailSource::rendered;
};

}  // namespace docul

#endif  // DOCUL_RENDER_HPP_
