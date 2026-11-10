// page_cache_fwd.hpp — public forward declarations for page-cache types.
//
// PageCache itself is internal (src/), but its Stats escape to consumers
// via Document (debug/testing). Keeping the definition out of public
// headers means public headers carry no PDFium or STL-container weight.
#ifndef DOCUL_PAGE_CACHE_FWD_HPP_
#define DOCUL_PAGE_CACHE_FWD_HPP_

#include <cstddef>

namespace docul {

struct PageCacheStats {
  size_t hits = 0;
  size_t misses = 0;
  size_t evictions = 0;
};

struct BitmapCacheStats {
  size_t hits = 0;
  size_t misses = 0;
  size_t evictions = 0;
  size_t evicted_bytes = 0;
  size_t bytes = 0;
  size_t entries = 0;
};

}  // namespace docul

#endif  // DOCUL_PAGE_CACHE_FWD_HPP_
