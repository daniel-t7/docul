#include "bitmap_payload.hpp"

#include <cstring>
#include <new>
#include <string>
#include <utility>

#include <fpdfview.h>

#include "pdfium_global.hpp"

namespace docul {

// ---------------------------------------------------------------------------
// BitmapPayload

BitmapPayload::BitmapPayload(void* bitmap, const uint8_t* pixels, int width,
                             int height, int stride, PixelFormat format)
    : bitmap_(bitmap),
      pixels_(pixels),
      width_(width),
      height_(height),
      stride_(stride),
      format_(format) {}

BitmapPayload::BitmapPayload(std::vector<uint8_t> bytes, int width, int height,
                             PixelFormat format)
    : bytes_(std::move(bytes)),
      width_(width),
      height_(height),
      stride_(width * 4),
      format_(format) {
  pixels_ = bytes_.data();
}

BitmapPayload::~BitmapPayload() {
  // Runs from DisposeQueue::drain(), i.e. under the global PDFium lock.
  if (bitmap_ != nullptr) {
    FPDFBitmap_Destroy(static_cast<FPDF_BITMAP>(bitmap_));
    bitmap_ = nullptr;
  }
}

PayloadPtr BitmapPayload::from_pdfium_owned(void* bitmap_ptr) {
  FPDF_BITMAP bitmap = static_cast<FPDF_BITMAP>(bitmap_ptr);
  if (bitmap == nullptr) {
    return nullptr;
  }
  // Our renderer only creates BGRA bitmaps; anything else (defensive) is
  // normalized through the copying path, which takes ownership as well.
  if (FPDFBitmap_GetFormat(bitmap) != FPDFBitmap_BGRA) {
    return from_pdfium_copy_bgra(bitmap_ptr);
  }

  const int width = FPDFBitmap_GetWidth(bitmap);
  const int height = FPDFBitmap_GetHeight(bitmap);
  const int stride = FPDFBitmap_GetStride(bitmap);
  const auto* pixels =
      static_cast<const uint8_t*>(FPDFBitmap_GetBuffer(bitmap));
  if (pixels == nullptr || width <= 0 || height <= 0 || stride <= 0) {
    FPDFBitmap_Destroy(bitmap);
    return nullptr;
  }

  BitmapPayload* raw = nullptr;
  try {
    raw = new BitmapPayload(bitmap_ptr, pixels, width, height, stride,
                            PixelFormat::bgra);
  } catch (const std::bad_alloc&) {
    FPDFBitmap_Destroy(bitmap);
    return nullptr;
  }
  try {
    return PayloadPtr(raw, PayloadDisposer{});
  } catch (...) {
    // shared_ptr invokes the deleter on control-block allocation failure, so
    // the payload is already queued for deferred destruction.
    return nullptr;
  }
}

PayloadPtr BitmapPayload::from_bytes(std::vector<uint8_t> bytes, int width,
                                     int height, PixelFormat format) {
  if (width <= 0 || height <= 0) {
    return nullptr;
  }
  const size_t expected = static_cast<size_t>(width) * height * 4;
  if (bytes.size() < expected) {
    return nullptr;
  }
  bytes.resize(expected);

  BitmapPayload* raw = nullptr;
  try {
    raw = new BitmapPayload(std::move(bytes), width, height, format);
  } catch (const std::bad_alloc&) {
    return nullptr;
  }
  try {
    return PayloadPtr(raw, PayloadDisposer{});
  } catch (...) {
    return nullptr;
  }
}

PayloadPtr BitmapPayload::from_pdfium_copy_bgra(void* bitmap_ptr) {
  FPDF_BITMAP bitmap = static_cast<FPDF_BITMAP>(bitmap_ptr);
  if (bitmap == nullptr) {
    return nullptr;
  }

  const int width = FPDFBitmap_GetWidth(bitmap);
  const int height = FPDFBitmap_GetHeight(bitmap);
  const int stride = FPDFBitmap_GetStride(bitmap);
  const int src_format = FPDFBitmap_GetFormat(bitmap);
  const auto* src = static_cast<const uint8_t*>(FPDFBitmap_GetBuffer(bitmap));
  if (src == nullptr || width <= 0 || height <= 0 || stride <= 0) {
    FPDFBitmap_Destroy(bitmap);
    return nullptr;
  }

  std::vector<uint8_t> out;
  try {
    out.resize(static_cast<size_t>(width) * height * 4);
  } catch (const std::bad_alloc&) {
    FPDFBitmap_Destroy(bitmap);
    return nullptr;
  }

  for (int y = 0; y < height; ++y) {
    const uint8_t* sp = src + static_cast<size_t>(y) * stride;
    uint8_t* dp = out.data() + static_cast<size_t>(y) * width * 4;
    for (int x = 0; x < width; ++x) {
      uint8_t b = 0;
      uint8_t g = 0;
      uint8_t r = 0;
      uint8_t a = 255;
      switch (src_format) {
        case FPDFBitmap_Gray:
          b = g = r = sp[0];
          sp += 1;
          break;
        case FPDFBitmap_BGR:
          b = sp[0];
          g = sp[1];
          r = sp[2];
          sp += 3;
          break;
        case FPDFBitmap_BGRx:
          b = sp[0];
          g = sp[1];
          r = sp[2];
          sp += 4;
          break;
        case FPDFBitmap_BGRA:
          b = sp[0];
          g = sp[1];
          r = sp[2];
          a = sp[3];
          sp += 4;
          break;
        case FPDFBitmap_BGRA_Premul:
          b = sp[0];
          g = sp[1];
          r = sp[2];
          a = sp[3];
          sp += 4;
          if (a != 0 && a != 255) {
            b = static_cast<uint8_t>(b * 255u / a);
            g = static_cast<uint8_t>(g * 255u / a);
            r = static_cast<uint8_t>(r * 255u / a);
          }
          break;
        default:
          b = sp[0];
          g = sp[1];
          r = sp[2];
          a = sp[3];
          sp += 4;
          break;
      }
      dp[0] = b;
      dp[1] = g;
      dp[2] = r;
      dp[3] = a;
      dp += 4;
    }
  }

  FPDFBitmap_Destroy(bitmap);
  return from_bytes(std::move(out), width, height, PixelFormat::bgra);
}

bool BitmapPayload::try_acquire_view() {
  int current = views_.load(std::memory_order_relaxed);
  while (current < kMaxViewsPerBitmap) {
    if (views_.compare_exchange_weak(current, current + 1,
                                     std::memory_order_acq_rel,
                                     std::memory_order_relaxed)) {
      return true;
    }
  }
  return false;
}

void BitmapPayload::release_view() {
  views_.fetch_sub(1, std::memory_order_acq_rel);
}

// ---------------------------------------------------------------------------
// DisposeQueue

DisposeQueue& DisposeQueue::instance() {
  static DisposeQueue queue;
  return queue;
}

void DisposeQueue::enqueue(BitmapPayload* payload) noexcept {
  if (payload == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  payload->next_dispose_ = head_;
  head_ = payload;
  ++queued_;
}

void DisposeQueue::drain() {
  BitmapPayload* batch = nullptr;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (head_ == nullptr) {
      return;
    }
    batch = head_;
    head_ = nullptr;
    queued_ = 0;
  }

  // FPDFBitmap_Destroy must be serialized with renders. The recursive lock
  // makes nested acquisition safe when a drain runs inside a render.
  PdfiumLock pdfium(PdfiumGlobal::instance().mutex());
  while (batch != nullptr) {
    BitmapPayload* next = batch->next_dispose_;
    delete batch;  // ~BitmapPayload -> FPDFBitmap_Destroy (if any)
    batch = next;
    ++destroyed_;
  }
}

size_t DisposeQueue::depth() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return queued_;
}

void PayloadDisposer::operator()(BitmapPayload* payload) const noexcept {
  DisposeQueue::instance().enqueue(payload);
}

// ---------------------------------------------------------------------------
// PixelView

PixelView::PixelView(std::shared_ptr<BitmapPayload> payload)
    : payload_(std::move(payload)) {}

PixelView::PixelView(PixelView&& other) noexcept
    : payload_(std::move(other.payload_)) {}

PixelView& PixelView::operator=(PixelView&& other) noexcept {
  if (this != &other) {
    if (payload_) {
      payload_->release_view();
      payload_.reset();
    }
    payload_ = std::move(other.payload_);
  }
  return *this;
}

PixelView::~PixelView() {
  if (payload_) {
    payload_->release_view();
    payload_.reset();
    DisposeQueue::instance().drain();
  }
}

const uint8_t* PixelView::data() const {
  return payload_ ? payload_->data() : nullptr;
}

int PixelView::width() const { return payload_ ? payload_->width() : 0; }
int PixelView::height() const { return payload_ ? payload_->height() : 0; }
int PixelView::stride() const { return payload_ ? payload_->stride() : 0; }
PixelFormat PixelView::format() const {
  return payload_ ? payload_->format() : PixelFormat::bgra;
}
size_t PixelView::byte_size() const {
  return payload_ ? payload_->byte_size() : 0;
}

// ---------------------------------------------------------------------------
// RenderedBitmap

RenderedBitmap::RenderedBitmap(std::shared_ptr<BitmapPayload> payload,
                               ThumbnailSource source)
    : payload_(std::move(payload)), source_(source) {}

RenderedBitmap::~RenderedBitmap() {
  if (payload_) {
    payload_.reset();  // last owner? deleter enqueues (never destroys inline)
    DisposeQueue::instance().drain();
  }
}

int RenderedBitmap::width() const { return payload_ ? payload_->width() : 0; }
int RenderedBitmap::height() const {
  return payload_ ? payload_->height() : 0;
}
int RenderedBitmap::stride() const {
  return payload_ ? payload_->stride() : 0;
}
PixelFormat RenderedBitmap::format() const {
  return payload_ ? payload_->format() : PixelFormat::bgra;
}
size_t RenderedBitmap::byte_size() const {
  return payload_ ? payload_->byte_size() : 0;
}

Result<PixelView> RenderedBitmap::lock() const {
  if (!payload_) {
    return Result<PixelView>::failure(docul_error::invalid_handle,
                                      "lock: bitmap is not valid");
  }
  if (!payload_->try_acquire_view()) {
    return Result<PixelView>::failure(
        docul_error::too_many_views,
        "lock: per-bitmap view cap reached (" +
            std::to_string(kMaxViewsPerBitmap) + ")");
  }
  return Result<PixelView>::success(PixelView(payload_));
}

Result<RenderedBitmap> RenderedBitmap::to_rgba() const {
  if (!payload_) {
    return Result<RenderedBitmap>::failure(docul_error::invalid_handle,
                                           "to_rgba: bitmap is not valid");
  }
  if (payload_->format() == PixelFormat::rgba) {
    return Result<RenderedBitmap>::success(*this);
  }

  const int w = payload_->width();
  const int h = payload_->height();
  const int src_stride = payload_->stride();
  const uint8_t* src = payload_->data();

  std::vector<uint8_t> out;
  try {
    out.resize(static_cast<size_t>(w) * h * 4);
  } catch (const std::bad_alloc&) {
    return Result<RenderedBitmap>::failure(docul_error::out_of_memory,
                                           "to_rgba: out of memory");
  }

  for (int y = 0; y < h; ++y) {
    const uint8_t* sp = src + static_cast<size_t>(y) * src_stride;
    uint8_t* dp = out.data() + static_cast<size_t>(y) * w * 4;
    for (int x = 0; x < w; ++x) {
      dp[0] = sp[2];  // R
      dp[1] = sp[1];  // G
      dp[2] = sp[0];  // B
      dp[3] = sp[3];  // A
      sp += 4;
      dp += 4;
    }
  }

  PayloadPtr converted =
      BitmapPayload::from_bytes(std::move(out), w, h, PixelFormat::rgba);
  if (!converted) {
    return Result<RenderedBitmap>::failure(docul_error::out_of_memory,
                                           "to_rgba: payload allocation failed");
  }
  return Result<RenderedBitmap>::success(
      RenderedBitmap(std::move(converted), source_));
}

std::vector<uint8_t> RenderedBitmap::copy_pixels() const {
  if (!payload_) {
    return {};
  }
  const int w = payload_->width();
  const int h = payload_->height();
  const int src_stride = payload_->stride();
  const size_t row_bytes = static_cast<size_t>(w) * 4;
  std::vector<uint8_t> out(row_bytes * h);
  for (int y = 0; y < h; ++y) {
    std::memcpy(out.data() + static_cast<size_t>(y) * row_bytes,
                payload_->data() + static_cast<size_t>(y) * src_stride,
                row_bytes);
  }
  return out;
}

}  // namespace docul
