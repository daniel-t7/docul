#ifndef DOCUL_SRC_BITMAP_CACHE_HPP_
#define DOCUL_SRC_BITMAP_CACHE_HPP_

#include <cstddef>
#include <cstdint>
#include <list>
#include <mutex>
#include <unordered_map>

#include "bitmap_payload.hpp"
#include "docul/page_cache_fwd.hpp"

namespace docul {

struct BitmapCacheKey {
  int page_index = 0;
  int width = 0;
  int height = 0;
  int scale_bucket = 0;
  int rotation = 0;
  uint32_t flags = 0;
  PixelFormat format = PixelFormat::bgra;

  bool operator==(const BitmapCacheKey& other) const {
    return page_index == other.page_index && width == other.width &&
           height == other.height && scale_bucket == other.scale_bucket &&
           rotation == other.rotation && flags == other.flags &&
           format == other.format;
  }
};

struct BitmapCacheKeyHash {
  size_t operator()(const BitmapCacheKey& key) const noexcept;
};

class BitmapCache {
 public:
  explicit BitmapCache(size_t budget_bytes);

  PayloadPtr find(const BitmapCacheKey& key);
  void insert(const BitmapCacheKey& key, PayloadPtr payload);
  void clear();
  void set_budget(size_t budget_bytes);
  size_t budget() const;
  BitmapCacheStats stats() const;

 private:
  struct Entry {
    BitmapCacheKey key;
    PayloadPtr payload;
    size_t bytes = 0;
  };

  using List = std::list<Entry>;

  void evict_locked(List::iterator entry);
  void trim_locked();

  mutable std::mutex mutex_;
  size_t budget_bytes_;
  size_t bytes_ = 0;
  List entries_;
  std::unordered_map<BitmapCacheKey, List::iterator, BitmapCacheKeyHash> index_;
  BitmapCacheStats stats_;
};

}  // namespace docul

#endif  // DOCUL_SRC_BITMAP_CACHE_HPP_
