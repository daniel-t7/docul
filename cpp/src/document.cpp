#include "docul/document.hpp"

#include <utility>

#include <fpdfview.h>

#include "document_impl.hpp"
#include "page_cache.hpp"
#include "pdfium_global.hpp"

namespace docul {

namespace {
constexpr size_t kDefaultBitmapCacheBudget = 96u * 1024u * 1024u;
}

DocumentImpl::~DocumentImpl() {
  // Order (implementation-plan §4.2): close cached pages, close the
  // document, then drop the library reference. All under the PDFium lock —
  // the recursive mutex makes these nested acquisitions safe.
  if (pages) {
    pages->clear();
    pages.reset();
  }
  if (bitmaps) {
    bitmaps->clear();
    bitmaps.reset();
  }
  if (doc) {
    PdfiumLock lock(global.mutex());
    FPDF_CloseDocument(reinterpret_cast<FPDF_DOCUMENT>(doc));
    doc = nullptr;
    global.release_locked();  // may run FPDF_DestroyLibrary when last ref
  }
}

Result<Page*> DocumentImpl::get_page_locked(int index) {
  const int count = FPDF_GetPageCount(reinterpret_cast<FPDF_DOCUMENT>(doc));
  if (index < 0 || index >= count) {
    return Result<Page*>::failure(
        docul_error::page_out_of_range,
        "page index " + std::to_string(index) + " out of range [0, " +
            std::to_string(count) + ")");
  }
  return pages->get(index);
}

namespace {

// Loads the PDFium document. MUST be called with the global PDFium lock
// held. The library is initialized *before* any PDFium call (plan §4.1);
// the reference is balanced either here (on failure) or by ~DocumentImpl
// (on success). On failure the error is read immediately in the same
// critical section (FPDF_GetLastError is process-global — §4.2).
Result<void*> load_pdfium_document(PdfiumGlobal& global, const char* path,
                                   const void* data, size_t size,
                                   const char* password) {
  global.retain_locked();  // 0→1 initializes the library (FPDF_InitLibraryWithConfig)

  FPDF_DOCUMENT doc = nullptr;
  if (path != nullptr) {
    doc = FPDF_LoadDocument(path, password);
  } else {
    doc = FPDF_LoadMemDocument64(data, static_cast<unsigned long>(size), password);
  }
  if (!doc) {
    // Same critical section as the failed call — nothing could interleave.
    const Error error =
        map_pdfium_error(FPDF_GetLastError(), path != nullptr ? "FPDF_LoadDocument"
                                                              : "FPDF_LoadMemDocument64");
    global.release_locked();  // balance: no document was created
    return Result<void*>::failure(error);
  }
  return Result<void*>::success(doc);
}

}  // namespace

Result<Document> Document::open_file(std::string_view path_utf8,
                                     std::optional<std::string_view> password) {
  if (path_utf8.empty()) {
    return Result<Document>::failure(docul_error::invalid_argument,
                                     "open_file: path must not be empty");
  }
  // FPDF_LoadDocument takes a NUL-terminated UTF-8 path.
  const std::string path(path_utf8);
  std::string pw_storage(password.value_or(std::string_view{}));
  const char* pw_c = password.has_value() ? pw_storage.c_str() : nullptr;

  PdfiumGlobal& global = PdfiumGlobal::instance();
  PdfiumLock lock(global.mutex());
  auto loaded = load_pdfium_document(global, path.c_str(), nullptr, 0, pw_c);
  if (!loaded) {
    return Result<Document>::failure(loaded.error());
  }

  Document document;
  document.impl_ = std::make_unique<DocumentImpl>(global);
  document.impl_->doc = loaded.take();
  document.impl_->pages = std::make_unique<PageCache>(
      [impl = document.impl_.get()](int index) -> Result<Page> {
        PdfiumLock inner_lock(impl->global.mutex());
        FPDF_PAGE page = FPDF_LoadPage(reinterpret_cast<FPDF_DOCUMENT>(impl->doc), index);
        if (!page) {
          return Result<Page>::failure(
              map_pdfium_error(FPDF_GetLastError(), "FPDF_LoadPage"));
        }
        return Result<Page>::success(Page(index, page));
      },
      kDefaultPageCacheCapacity);
  document.impl_->bitmaps =
      std::make_unique<BitmapCache>(kDefaultBitmapCacheBudget);
  return Result<Document>::success(std::move(document));
}

Result<Document> Document::open_memory(std::vector<uint8_t> bytes,
                                       std::optional<std::string_view> password) {
  if (bytes.empty()) {
    return Result<Document>::failure(docul_error::invalid_argument,
                                     "open_memory: buffer must not be empty");
  }
  std::string pw_storage(password.value_or(std::string_view{}));
  const char* pw_c = password.has_value() ? pw_storage.c_str() : nullptr;

  PdfiumGlobal& global = PdfiumGlobal::instance();
  // The buffer must outlive the FPDF_DOCUMENT (FPDF_LoadMemDocument64
  // requirement). Take ownership *before* PDFium can reference it, and keep
  // it alive via the Impl — even on the early-error path below.
  auto impl = std::make_unique<DocumentImpl>(global);
  impl->memory_buffer = std::move(bytes);

  PdfiumLock lock(global.mutex());
  auto loaded = load_pdfium_document(global, nullptr,
                                     impl->memory_buffer.data(),
                                     impl->memory_buffer.size(), pw_c);
  if (!loaded) {
    return Result<Document>::failure(loaded.error());
  }

  Document document;
  impl->doc = loaded.take();
  impl->pages = std::make_unique<PageCache>(
      [raw = impl.get()](int index) -> Result<Page> {
        PdfiumLock inner_lock(raw->global.mutex());
        FPDF_PAGE page = FPDF_LoadPage(reinterpret_cast<FPDF_DOCUMENT>(raw->doc), index);
        if (!page) {
          return Result<Page>::failure(
              map_pdfium_error(FPDF_GetLastError(), "FPDF_LoadPage"));
        }
        return Result<Page>::success(Page(index, page));
      },
      kDefaultPageCacheCapacity);
  impl->bitmaps = std::make_unique<BitmapCache>(kDefaultBitmapCacheBudget);
  document.impl_ = std::move(impl);
  return Result<Document>::success(std::move(document));
}

Document::Document(Document&&) noexcept = default;

Document::~Document() = default;  // ~DocumentImpl does the ordered teardown

int Document::page_count() const {
  if (!impl_) {
    return 0;
  }
  PdfiumLock lock(impl_->global.mutex());
  return FPDF_GetPageCount(reinterpret_cast<FPDF_DOCUMENT>(impl_->doc));
}

Result<SizeF> Document::page_size_points(int index) const {
  if (!impl_) {
    return Result<SizeF>::failure(docul_error::invalid_handle,
                                  "page_size_points: document is not open");
  }
  const int count = page_count();
  if (index < 0 || index >= count) {
    return Result<SizeF>::failure(
        docul_error::page_out_of_range,
        "page_size_points: index " + std::to_string(index) + " out of range [0, " +
            std::to_string(count) + ")");
  }
  PdfiumLock lock(impl_->global.mutex());
  FS_SIZEF size;
  if (!FPDF_GetPageSizeByIndexF(reinterpret_cast<FPDF_DOCUMENT>(impl_->doc), index, &size)) {
    return Result<SizeF>::failure(
        map_pdfium_error(FPDF_GetLastError(), "FPDF_GetPageSizeByIndexF"));
  }
  return Result<SizeF>::success(SizeF{size.width, size.height});
}

Result<Page*> Document::page(int index) {
  if (!impl_) {
    return Result<Page*>::failure(docul_error::invalid_handle,
                                  "page: document is not open");
  }
  const int count = page_count();
  if (index < 0 || index >= count) {
    return Result<Page*>::failure(
        docul_error::page_out_of_range,
        "page: index " + std::to_string(index) + " out of range [0, " +
            std::to_string(count) + ")");
  }
  return impl_->pages->get(index);
}

void Document::set_page_cache_capacity(size_t capacity) {
  if (impl_) {
    impl_->pages->set_capacity(capacity);
  }
}

size_t Document::cached_page_count() const {
  return impl_ ? impl_->pages->size() : 0;
}

const PageCacheStats& Document::page_cache_stats() const {
  static const PageCacheStats kEmpty{};
  return impl_ ? impl_->pages->stats() : kEmpty;
}

void Document::set_bitmap_cache_budget(size_t budget_bytes) {
  if (impl_) {
    impl_->bitmaps->set_budget(budget_bytes);
  }
}

size_t Document::bitmap_cache_budget() const {
  return impl_ ? impl_->bitmaps->budget() : 0;
}

BitmapCacheStats Document::bitmap_cache_stats() const {
  return impl_ ? impl_->bitmaps->stats() : BitmapCacheStats{};
}

void Document::clear_bitmap_cache() {
  if (impl_) {
    impl_->bitmaps->clear();
  }
}

}  // namespace docul
