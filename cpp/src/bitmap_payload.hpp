// bitmap_payload.hpp — refcounted pixel storage + the deferred dispose queue.
//
// This is the heart of the eviction-vs-reader safety model
// (implementation-plan §4.7):
//
//   shared_ptr<BitmapPayload> owners:
//     1. RenderedBitmap handle
//     2. BitmapCache entry            (Phase 3)
//     3. PixelView                    (each open zero-copy view)
//
// The last owner dropping its reference never destroys inline. The custom
// deleter only enqueues the payload; `DisposeQueue::drain()` later deletes it
// while holding the global PDFium lock (FPDFBitmap_Destroy is a PDFium call
// and must be serialized with renders). This makes use-after-free impossible
// by construction and avoids the cache-mutex <-> PDFium-lock ABBA deadlock.
#ifndef DOCUL_SRC_BITMAP_PAYLOAD_HPP_
#define DOCUL_SRC_BITMAP_PAYLOAD_HPP_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "docul/render.hpp"

namespace docul {

class BitmapPayload;

// Custom shared_ptr deleter: never destroys inline — enqueues for deferred
// destruction under the PDFium lock.
struct PayloadDisposer {
  void operator()(BitmapPayload* payload) const noexcept;
};

using PayloadPtr = std::shared_ptr<BitmapPayload>;

// Immutable pixel storage. Either backed by an owned FPDF_BITMAP (zero-copy
// render output) or by an owned byte buffer (RGBA conversion, thumbnails).
class BitmapPayload {
 public:
  // Takes ownership of `bitmap` (must be an FPDF_BITMAP created by us).
  // Reads its metadata. MUST be called with the PDFium lock held. If the
  // bitmap is not BGRA it is copied to a canonical BGRA buffer instead.
  static PayloadPtr from_pdfium_owned(void* bitmap);

  // Owns a tightly packed BGRA/RGBA buffer (stride == width * 4).
  static PayloadPtr from_bytes(std::vector<uint8_t> bytes, int width,
                               int height, PixelFormat format);

  // Copies a PDFium bitmap (any supported format) into an owned BGRA buffer
  // with opaque alpha, then destroys the PDFium bitmap. MUST be called with
  // the PDFium lock held. Used for embedded /Thumb images.
  static PayloadPtr from_pdfium_copy_bgra(void* bitmap);

  ~BitmapPayload();

  BitmapPayload(const BitmapPayload&) = delete;
  BitmapPayload& operator=(const BitmapPayload&) = delete;

  int width() const { return width_; }
  int height() const { return height_; }
  int stride() const { return stride_; }
  PixelFormat format() const { return format_; }
  const uint8_t* data() const { return pixels_; }
  size_t byte_size() const { return static_cast<size_t>(stride_) * height_; }

  // Per-bitmap view cap accounting (§4.7 rule 2). Returns false when the cap
  // is reached; the caller maps that to `too_many_views`.
  bool try_acquire_view();
  void release_view();

 private:
  friend class DisposeQueue;

  BitmapPayload(void* bitmap, const uint8_t* pixels, int width, int height,
                int stride, PixelFormat format);
  BitmapPayload(std::vector<uint8_t> bytes, int width, int height,
                PixelFormat format);

  void* bitmap_ = nullptr;      // owned FPDF_BITMAP (null for bytes-backed)
  std::vector<uint8_t> bytes_;  // owned pixels (empty for bitmap-backed)
  const uint8_t* pixels_ = nullptr;
  int width_ = 0;
  int height_ = 0;
  int stride_ = 0;
  PixelFormat format_ = PixelFormat::bgra;
  std::atomic<int> views_{0};
  BitmapPayload* next_dispose_ = nullptr;  // intrusive dispose-queue link
};

// Upper bound on simultaneously open views per bitmap. Bounds the amount of
// pixel memory pinned by leaked/forgotten readers.
inline constexpr int kMaxViewsPerBitmap = 8;

// Global deferred-destruction queue. Enqueue is cheap (one small mutex, no
// PDFium calls). Drain runs at safe points (after renders, view releases,
// handle destroys) and deletes payloads under the PDFium lock.
class DisposeQueue {
 public:
  static DisposeQueue& instance();

  // Intrusive O(1) enqueue — no allocation, safe to call from the shared_ptr
  // deleter on any thread. Never calls PDFium.
  void enqueue(BitmapPayload* payload) noexcept;
  void drain();

  // Test/debug metrics.
  size_t depth() const;
  uint64_t destroyed() const { return destroyed_.load(); }

 private:
  DisposeQueue() = default;

  mutable std::mutex mutex_;
  BitmapPayload* head_ = nullptr;
  size_t queued_ = 0;
  std::atomic<uint64_t> destroyed_{0};
};

}  // namespace docul

#endif  // DOCUL_SRC_BITMAP_PAYLOAD_HPP_
