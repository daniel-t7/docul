// page_cache_test.cpp — PageCache edge cases exercised through Document
// (the cache is not part of the public API; Document is its only consumer).
#include <gtest/gtest.h>

#include "docul/document.hpp"

namespace docul {
namespace {

Document open_multipage() {
  auto result =
      Document::open_file(std::string(DOCUL_TEST_FIXTURES_DIR) + "/multipage.pdf");
  if (!result.ok()) {
    ADD_FAILURE() << "failed to open fixture: " << result.error().message();
  }
  return result.take();
}

TEST(PageCacheTest, CapacityOfOneKeepsOnlyLatestPage) {
  Document doc = open_multipage();
  doc.set_page_cache_capacity(1);

  ASSERT_TRUE(doc.page(0).ok());  // cache: {0}
  ASSERT_TRUE(doc.page(1).ok());  // evicts 0 → cache: {1}
  EXPECT_EQ(doc.cached_page_count(), 1u);
  EXPECT_EQ(doc.page_cache_stats().evictions, 1u);

  // Re-requesting page 0 forces another load + eviction.
  auto again = doc.page(0);
  ASSERT_TRUE(again.ok());
  EXPECT_EQ(doc.page_cache_stats().evictions, 2u);
  EXPECT_EQ(doc.page_cache_stats().misses, 3u);
}

TEST(PageCacheTest, ShrinkingCapacityEvictsDownToNewLimit) {
  Document doc = open_multipage();
  doc.set_page_cache_capacity(5);  // default

  for (int i = 0; i < 5; ++i) {
    ASSERT_TRUE(doc.page(i).ok());
  }
  EXPECT_EQ(doc.cached_page_count(), 5u);

  doc.set_page_cache_capacity(2);
  // Next miss trims the cache to the new capacity in one go.
  ASSERT_TRUE(doc.page(5).ok());
  EXPECT_EQ(doc.cached_page_count(), 2u);
  EXPECT_GE(doc.page_cache_stats().evictions, 4u);
}

TEST(PageCacheTest, EvictedPageReloadsCorrectly) {
  Document doc = open_multipage();
  doc.set_page_cache_capacity(2);

  auto p0 = doc.page(0);
  ASSERT_TRUE(p0.ok());
  const float width_before = p0.value()->width_points();

  for (int i = 1; i < 6; ++i) {  // churn page 0 out completely
    ASSERT_TRUE(doc.page(i).ok());
  }

  auto p0_again = doc.page(0);
  ASSERT_TRUE(p0_again.ok());
  EXPECT_FLOAT_EQ(p0_again.value()->width_points(), width_before);
  EXPECT_EQ(p0_again.value()->index(), 0);
}

TEST(PageCacheTest, StatsStartAtZero) {
  Document doc = open_multipage();
  EXPECT_EQ(doc.page_cache_stats().hits, 0u);
  EXPECT_EQ(doc.page_cache_stats().misses, 0u);
  EXPECT_EQ(doc.page_cache_stats().evictions, 0u);
}

}  // namespace
}  // namespace docul
