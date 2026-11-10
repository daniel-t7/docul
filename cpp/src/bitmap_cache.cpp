#include "bitmap_cache.hpp"

#include <limits>
#include <utility>

namespace docul {

namespace {

size_t hash_combine(size_t seed, size_t value) {
  return seed ^ (value + static_cast<size_t>(0x9e3779b9) + (seed << 6) +
                 (seed >> 2));
}

}  // namespace

size_t BitmapCacheKeyHash::operator()(const BitmapCacheKey& key) const noexcept {
  size_t hash = std::hash<int>{}(key.page_index);
  hash = hash_combine(hash, std::hash<int>{}(key.width));
  hash = hash_combine(hash, std::hash<int>{}(key.height));
  hash = hash_combine(hash, std::hash<int>{}(key.scale_bucket));
  hash = hash_combine(hash, std::hash<int>{}(key.rotation));
  hash = hash_combine(hash, std::hash<uint32_t>{}(key.flags));
  return hash_combine(hash, std::hash<int>{}(static_cast<int>(key.format)));
}

BitmapCache::BitmapCache(size_t budget_bytes) : budget_bytes_(budget_bytes) {}

PayloadPtr BitmapCache::find(const BitmapCacheKey& key) {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = index_.find(key);
  if (found == index_.end()) {
    ++stats_.misses;
    return nullptr;
  }
  entries_.splice(entries_.begin(), entries_, found->second);
  ++stats_.hits;
  return entries_.front().payload;
}

void BitmapCache::insert(const BitmapCacheKey& key, PayloadPtr payload) {
  if (!payload) {
    return;
  }
  const size_t payload_bytes = payload->byte_size();
  if (payload_bytes == 0) {
    return;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  const auto existing = index_.find(key);
  if (existing != index_.end()) {
    bytes_ -= existing->second->bytes;
    entries_.erase(existing->second);
    index_.erase(existing);
  }
  if (payload_bytes > budget_bytes_) {
    return;
  }

  entries_.push_front(Entry{key, std::move(payload), payload_bytes});
  index_[key] = entries_.begin();
  bytes_ += payload_bytes;
  trim_locked();
}

void BitmapCache::evict_locked(List::iterator entry) {
  bytes_ -= entry->bytes;
  stats_.evicted_bytes += entry->bytes;
  ++stats_.evictions;
  index_.erase(entry->key);
  entries_.erase(entry);
}

void BitmapCache::trim_locked() {
  while (bytes_ > budget_bytes_ && !entries_.empty()) {
    evict_locked(std::prev(entries_.end()));
  }
  stats_.bytes = bytes_;
  stats_.entries = entries_.size();
}

void BitmapCache::clear() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    index_.clear();
    entries_.clear();
    bytes_ = 0;
    stats_.bytes = 0;
    stats_.entries = 0;
  }
  DisposeQueue::instance().drain();
}

void BitmapCache::set_budget(size_t budget_bytes) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    budget_bytes_ = budget_bytes;
    trim_locked();
  }
  DisposeQueue::instance().drain();
}

size_t BitmapCache::budget() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return budget_bytes_;
}

BitmapCacheStats BitmapCache::stats() const {
  std::lock_guard<std::mutex> lock(mutex_);
  BitmapCacheStats result = stats_;
  result.bytes = bytes_;
  result.entries = entries_.size();
  return result;
}

}  // namespace docul
