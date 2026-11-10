// page_test.cpp — Page metadata via Document::page() (RAII + cache path).
#include <gtest/gtest.h>

#include "docul/document.hpp"

namespace docul {
namespace {

class PageTest : public ::testing::Test {
 protected:
  Document open(const char* fixture) {
    auto result = Document::open_file(std::string(DOCUL_TEST_FIXTURES_DIR) + "/" + fixture);
    if (!result.ok()) {
      ADD_FAILURE() << "failed to open fixture: " << result.error().message();
    }
    return result.take();
  }
};

TEST_F(PageTest, ReportsDimensionsAndRotation) {
  Document doc = open("hello.pdf");
  auto page_result = doc.page(0);
  ASSERT_TRUE(page_result.ok()) << page_result.error().message();
  Page* page = page_result.value();

  EXPECT_FLOAT_EQ(page->width_points(), 595.0f);
  EXPECT_FLOAT_EQ(page->height_points(), 842.0f);

  auto rotation = page->rotation_degrees();
  ASSERT_TRUE(rotation.ok()) << rotation.error().message();
  EXPECT_EQ(rotation.value(), 0);
}

TEST_F(PageTest, ReportsBoundingBox) {
  Document doc = open("hello.pdf");
  auto page_result = doc.page(0);
  ASSERT_TRUE(page_result.ok()) << page_result.error().message();
  Page* page = page_result.value();

  auto bbox = page->bounding_box();
  ASSERT_TRUE(bbox.ok()) << bbox.error().message();
  // MediaBox [0 0 595 842]; origin is bottom-left (§4.3).
  EXPECT_FLOAT_EQ(bbox.value().left, 0.0f);
  EXPECT_FLOAT_EQ(bbox.value().bottom, 0.0f);
  EXPECT_FLOAT_EQ(bbox.value().right, 595.0f);
  EXPECT_FLOAT_EQ(bbox.value().top, 842.0f);
}

TEST_F(PageTest, PageIsServedFromCacheOnSecondRequest) {
  Document doc = open("multipage.pdf");

  auto first = doc.page(3);
  ASSERT_TRUE(first.ok());
  const size_t misses_after_first = doc.page_cache_stats().misses;

  auto second = doc.page(3);
  ASSERT_TRUE(second.ok());
  EXPECT_EQ(doc.page_cache_stats().misses, misses_after_first);  // no new miss
  EXPECT_EQ(doc.page_cache_stats().hits, 1u);                     // first hit
  EXPECT_EQ(first.value(), second.value());                       // same handle
  EXPECT_EQ(doc.cached_page_count(), 1u);
}

TEST_F(PageTest, CacheEvictsLeastRecentlyUsed) {
  Document doc = open("multipage.pdf");
  doc.set_page_cache_capacity(2);

  ASSERT_TRUE(doc.page(0).ok());               // cache: {0}
  ASSERT_TRUE(doc.page(1).ok());               // cache: {1, 0} (1 = MRU)
  ASSERT_TRUE(doc.page(2).ok());               // evicts 0 → cache: {2, 1}
  EXPECT_EQ(doc.cached_page_count(), 2u);
  EXPECT_EQ(doc.page_cache_stats().evictions, 1u);

  // Page 1 is still cached (it was MRU-2), page 0 was the LRU victim.
  ASSERT_TRUE(doc.page(1).ok());
  EXPECT_EQ(doc.page_cache_stats().misses, 3u);  // 0, 1, 2 loaded — 1 was a hit

  auto zero = doc.page(0);                       // miss again → evicts LRU
  ASSERT_TRUE(zero.ok());
  EXPECT_EQ(doc.page_cache_stats().misses, 4u);
}

TEST_F(PageTest, PagesAcrossDocumentsAreIndependent) {
  Document doc_a = open("hello.pdf");
  Document doc_b = open("multipage.pdf");

  auto page_a = doc_a.page(0);
  auto page_b = doc_b.page(0);
  ASSERT_TRUE(page_a.ok());
  ASSERT_TRUE(page_b.ok());
  EXPECT_FLOAT_EQ(page_a.value()->width_points(), 595.0f);
  EXPECT_FLOAT_EQ(page_b.value()->width_points(), 595.0f);
  EXPECT_NE(page_a.value(), page_b.value());
}

}  // namespace
}  // namespace docul
