#include "page_cache.hpp"

#include <fpdfview.h>

#include "pdfium_global.hpp"

namespace docul {

PageCache::PageCache(PageLoader loader, size_t capacity)
    : loader_(std::move(loader)), capacity_(capacity) {}

PageCache::~PageCache() { clear(); }

Result<Page*> PageCache::get(int index) {
  PdfiumLock lock(PdfiumGlobal::instance().mutex());

  if (Page* cached = find_mru_locked(index)) {
    ++stats_.hits;
    return Result<Page*>::success(cached);
  }
  ++stats_.misses;

  auto loaded = loader_(index);
  if (!loaded) {
    return Result<Page*>::failure(loaded.error());
  }
  entries_.emplace_front(index,
                          std::make_unique<Page>(loaded.take()));

  while (entries_.size() > capacity_) {
    evict_lru_locked();
  }
  return Result<Page*>::success(entries_.front().second.get());
}

Page* PageCache::find_mru_locked(int index) {
  for (auto it = entries_.begin(); it != entries_.end(); ++it) {
    if (it->first == index) {
      entries_.splice(entries_.begin(), entries_, it);  // promote to MRU
      return entries_.front().second.get();
    }
  }
  return nullptr;
}

void PageCache::evict_lru_locked() {
  if (entries_.empty()) {
    return;
  }
  // The tail is the LRU entry; ~Page() closes the handle under the (already
  // held, recursive) PDFium lock.
  entries_.pop_back();
  ++stats_.evictions;
}

void PageCache::clear() {
  PdfiumLock lock(PdfiumGlobal::instance().mutex());
  entries_.clear();  // ~Page() per entry — FPDF_ClosePage under the lock
}

}  // namespace docul
