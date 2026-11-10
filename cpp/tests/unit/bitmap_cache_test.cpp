#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "docul/document.hpp"

namespace docul {
namespace {

class BitmapCacheTest : public ::testing::Test {
 protected:
  Document open() {
    auto result = Document::open_file(std::string(DOCUL_TEST_FIXTURES_DIR) +
                                      "/hello.pdf");
    EXPECT_TRUE(result.ok()) << result.error().message();
    return result.take();
  }
};

TEST_F(BitmapCacheTest, ReusesRenderedPayloadAndReportsHit) {
  Document doc = open();
  const auto before = doc.bitmap_cache_stats();

  auto first = doc.render(RenderRequest::for_scale(0, 0.5f));
  ASSERT_TRUE(first.ok()) << first.error().message();
  auto after_first = doc.bitmap_cache_stats();
  EXPECT_EQ(after_first.misses, before.misses + 1);
  EXPECT_EQ(after_first.entries, 1u);

  auto second = doc.render(RenderRequest::for_scale(0, 0.5f));
  ASSERT_TRUE(second.ok()) << second.error().message();
  auto after_second = doc.bitmap_cache_stats();
  EXPECT_EQ(after_second.hits, after_first.hits + 1);
  EXPECT_EQ(second.value().copy_pixels(), first.value().copy_pixels());
}

TEST_F(BitmapCacheTest, NoCacheBypassesLookupAndInsertion) {
  Document doc = open();
  RenderRequest request = RenderRequest::for_scale(0, 0.5f);
  request.no_cache = true;

  auto rendered = doc.render(request);
  ASSERT_TRUE(rendered.ok()) << rendered.error().message();
  const auto stats = doc.bitmap_cache_stats();
  EXPECT_EQ(stats.hits, 0u);
  EXPECT_EQ(stats.misses, 0u);
  EXPECT_EQ(stats.entries, 0u);
}

TEST_F(BitmapCacheTest, BudgetEvictsLeastRecentlyUsedEntry) {
  Document doc = open();
  doc.set_bitmap_cache_budget(300'000);

  auto first = doc.render(RenderRequest::for_scale(0, 0.25f));
  ASSERT_TRUE(first.ok()) << first.error().message();
  auto second = doc.render(RenderRequest::for_scale(0, 0.35f));
  ASSERT_TRUE(second.ok()) << second.error().message();

  const auto stats = doc.bitmap_cache_stats();
  EXPECT_EQ(stats.entries, 1u);
  EXPECT_GT(stats.evictions, 0u);
  EXPECT_GT(stats.evicted_bytes, 0u);
  EXPECT_LE(stats.bytes, doc.bitmap_cache_budget());
}

TEST_F(BitmapCacheTest, ClearDetachesPinnedPayloadWithoutInvalidatingView) {
  Document doc = open();
  auto rendered = doc.render(RenderRequest::for_scale(0, 0.25f));
  ASSERT_TRUE(rendered.ok()) << rendered.error().message();
  auto view_result = rendered.value().lock();
  ASSERT_TRUE(view_result.ok()) << view_result.error().message();
  PixelView view = view_result.take();
  const uint8_t sample = view.data()[0];

  doc.clear_bitmap_cache();
  EXPECT_EQ(doc.bitmap_cache_stats().entries, 0u);
  EXPECT_EQ(view.data()[0], sample);
  EXPECT_TRUE(rendered.value().valid());
}

TEST_F(BitmapCacheTest, BudgetBoundsChurnWhileViewsRemainReadable) {
  Document doc = open();
  constexpr size_t kBudget = 2u * 1024u * 1024u;
  doc.set_bitmap_cache_budget(kBudget);
  std::vector<PixelView> pinned;
  pinned.reserve(50);

  for (int i = 0; i < 50; ++i) {
    auto rendered = doc.render(RenderRequest::for_target_size(
        0, 100 + i * 3, 140 + i * 2));
    ASSERT_TRUE(rendered.ok()) << rendered.error().message();
    auto view = rendered.value().lock();
    ASSERT_TRUE(view.ok()) << view.error().message();
    pinned.push_back(view.take());
  }

  const auto stats = doc.bitmap_cache_stats();
  EXPECT_LE(stats.bytes, kBudget);
  EXPECT_GT(stats.evictions, 0u);
  for (const PixelView& view : pinned) {
    ASSERT_NE(view.data(), nullptr);
    EXPECT_GT(view.width(), 0);
    EXPECT_GT(view.height(), 0);
  }
  doc.clear_bitmap_cache();
  EXPECT_EQ(doc.bitmap_cache_stats().bytes, 0u);
  pinned.clear();
}

TEST_F(BitmapCacheTest, MovedFromDocumentReportsEmptyCache) {
  auto opened = Document::open_file(std::string(DOCUL_TEST_FIXTURES_DIR) +
                                    "/hello.pdf");
  ASSERT_TRUE(opened.ok()) << opened.error().message();
  Document doc = opened.take();
  Document moved = std::move(doc);

  EXPECT_EQ(doc.bitmap_cache_budget(), 0u);
  EXPECT_EQ(doc.bitmap_cache_stats().entries, 0u);
  doc.clear_bitmap_cache();
  EXPECT_TRUE(moved.render(RenderRequest::for_scale(0, 0.1f)).ok());
}

}  // namespace
}  // namespace docul
