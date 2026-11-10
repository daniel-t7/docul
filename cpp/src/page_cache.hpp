// page_cache.hpp — per-document LRU cache of loaded page handles.
//
// Capacity defaults to ~5 pages (visible page ± neighbours). Loading a page
// and evicting one both happen under the global PDFium lock, so nothing can
// race with an in-flight render. All methods take that lock themselves
// (recursively — composition is safe).
//
// Pages are never exposed outside the core, so — unlike pixel data — there is
// no refcounting here: eviction always closes the FPDF_PAGE immediately
// (implementation-plan §4.6).
#ifndef DOCUL_SRC_PAGE_CACHE_HPP_
#define DOCUL_SRC_PAGE_CACHE_HPP_

#include <cstddef>
#include <functional>
#include <list>
#include <memory>
#include <utility>

#include "docul/error.hpp"
#include "docul/page.hpp"
#include "docul/page_cache_fwd.hpp"

namespace docul {

// Default LRU capacity: the visible page ± neighbours (implementation-plan
// §4.6).
inline constexpr size_t kDefaultPageCacheCapacity = 5;

class PageCache {
 public:
  // `load_page` is supplied by the owning document (loads via PDFium).
  using PageLoader = std::function<Result<Page>(int index)>;

  PageCache(PageLoader loader, size_t capacity);
  ~PageCache();  // closes all cached pages under the PDFium lock

  PageCache(const PageCache&) = delete;
  PageCache& operator=(const PageCache&) = delete;

  // Returns a borrowed pointer to the page (MRU after this call).
  // On miss: loads via the loader, then evicts the LRU tail if needed.
  Result<Page*> get(int index);

  void clear();  // close everything (document is closing)

  size_t size() const { return entries_.size(); }
  void set_capacity(size_t capacity) { capacity_ = capacity; }
  size_t capacity() const { return capacity_; }

  // Test/debug metrics (implementation-plan §4.6).
  const PageCacheStats& stats() const { return stats_; }

 private:
  Page* find_mru_locked(int index);  // moves the entry to the front
  void evict_lru_locked();

  PageLoader loader_;
  size_t capacity_;
  std::list<std::pair<int, std::unique_ptr<Page>>> entries_;  // front = MRU
  PageCacheStats stats_;
};

}  // namespace docul

#endif  // DOCUL_SRC_PAGE_CACHE_HPP_
