// document.hpp — one loaded PDF document (path- or memory-backed).
//
// `Document` is move-only. It owns:
//   * the FPDF_DOCUMENT handle (released in the destructor),
//   * the backing memory buffer when opened from memory — PDFium requires
//     the buffer to stay valid for the lifetime of the document (§4.2),
//   * the per-document PageCache.
//
// All methods are thread-safe: they serialize through the global PDFium
// lock (implementation-plan §5). Errors come back as Result<T> — load
// failures map FPDF_GetLastError() to stable docul_error codes, read
// immediately under the same lock hold that saw the failure.
#ifndef DOCUL_DOCUMENT_HPP_
#define DOCUL_DOCUMENT_HPP_

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "docul/error.hpp"
#include "docul/page.hpp"
#include "docul/render.hpp"
#include "page_cache_fwd.hpp"

namespace docul {

struct DocumentImpl;  // internal, defined in src/document_impl.hpp
struct TextMatch;
struct Link;
Result<std::string> extract_text(const class Document&, int);
Result<std::vector<TextMatch>> find_text(const class Document&, int, std::string_view);
Result<std::vector<Link>> enumerate_links(const class Document&, int);

class Document {
 public:
  Document(Document&&) noexcept;
  Document(const Document&) = delete;
  Document& operator=(const Document&) = delete;
  Document& operator=(Document&&) = delete;
  ~Document();

  // Opens a PDF from a filesystem path (UTF-8). `password` is used when the
  // document is encrypted (PDFium auto-converts UTF-8/Latin-1 encodings).
  static Result<Document> open_file(std::string_view path_utf8,
                                     std::optional<std::string_view> password = {});

  // Opens a PDF from an in-memory buffer. The buffer is copied into the
  // document and kept alive until it is closed.
  static Result<Document> open_memory(std::vector<uint8_t> bytes,
                                      std::optional<std::string_view> password = {});

  // Number of pages (0 for a valid empty document).
  int page_count() const;

  // Page size in PDF points by index, without loading the page.
  Result<SizeF> page_size_points(int index) const;

  // Borrowed page handle served from the LRU cache (loads on miss).
  // Valid under the PDFium lock discipline — see page.hpp.
  Result<Page*> page(int index);

  // Renders a page (or a display-space region) into a refcounted bitmap.
  // Geometry is clamped to a safety maximum (8192 px/side, 16 Mpx total) to
  // avoid OOM on absurd zoom levels; the returned bitmap reports the actual
  // size. Format conversion (BGRA -> RGBA) runs outside the PDFium lock.
  Result<RenderedBitmap> render(const RenderRequest& request);
  Result<RenderedBitmap> render_region(const RegionRequest& request);

  // Embedded /Thumb if available, otherwise a rendered fallback whose longest
  // side is `max_edge_px`. `source` distinguishes the two (may be stale).
  Result<Thumbnail> render_thumbnail(int page_index, uint32_t max_edge_px = 256,
                                     PixelFormat format = PixelFormat::bgra);

  // Page-cache tuning / metrics (implementation-plan §4.6).
  void set_page_cache_capacity(size_t capacity);
  size_t cached_page_count() const;
  const PageCacheStats& page_cache_stats() const;

  // Configure the per-document rendered-bitmap cache. A zero budget disables
  // retention while preserving correct rendering behavior.
  void set_bitmap_cache_budget(size_t budget_bytes);
  size_t bitmap_cache_budget() const;
  BitmapCacheStats bitmap_cache_stats() const;
  void clear_bitmap_cache();

 private:
  friend Result<std::string> extract_text(const Document&, int);
  friend Result<std::vector<TextMatch>> find_text(const Document&, int,
                                                  std::string_view);
  friend Result<std::vector<Link>> enumerate_links(const Document&, int);
  friend Result<RenderedBitmap> render_progressive(
      Document&, const RenderRequest&, const std::function<bool()>&);
  Document() = default;

  std::unique_ptr<DocumentImpl> impl_;
};

}  // namespace docul

#endif  // DOCUL_DOCUMENT_HPP_
