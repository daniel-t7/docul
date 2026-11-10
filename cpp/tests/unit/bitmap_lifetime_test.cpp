// bitmap_lifetime_test.cpp — refcounted pixel ownership (§4.7): views outlive
// handles, the per-bitmap view cap, zero-copy sharing, deferred destruction.
#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "bitmap_payload.hpp"  // internal: DisposeQueue, kMaxViewsPerBitmap
#include "docul/document.hpp"

namespace docul {
namespace {

class BitmapLifetimeTest : public ::testing::Test {
 protected:
  Document open(const char* fixture) {
    auto result = Document::open_file(std::string(DOCUL_TEST_FIXTURES_DIR) +
                                      "/" + fixture);
    if (!result.ok()) {
      ADD_FAILURE() << "failed to open fixture: " << result.error().message();
    }
    return result.take();
  }
};

TEST_F(BitmapLifetimeTest, ViewOutlivesBitmapHandle) {
  Document doc = open("hello.pdf");

  std::optional<PixelView> view;
  std::vector<uint8_t> sample;
  int width = 0;
  int height = 0;
  int stride = 0;
  {
    auto rendered = doc.render(RenderRequest::for_scale(0, 1.0f));
    ASSERT_TRUE(rendered.ok()) << rendered.error().message();
    auto locked = rendered.value().lock();
    ASSERT_TRUE(locked.ok()) << locked.error().message();

    view = locked.take();
    width = view->width();
    height = view->height();
    stride = view->stride();
    ASSERT_GT(stride, 0);
    sample.assign(view->data(), view->data() + stride);
  }  // handle and Result are gone; the view still owns the payload

  ASSERT_TRUE(view.has_value());
  EXPECT_EQ(view->width(), width);
  EXPECT_EQ(view->height(), height);
  EXPECT_EQ(view->stride(), stride);
  EXPECT_EQ(std::memcmp(view->data(), sample.data(), sample.size()), 0);
}

TEST_F(BitmapLifetimeTest, CopyHandleSharesAndKeepsPayloadAlive) {
  Document doc = open("hello.pdf");

  RenderedBitmap copy;
  std::vector<uint8_t> pixels;
  {
    RenderRequest request = RenderRequest::for_scale(0, 0.5f);
    request.no_cache = true;
    auto rendered = doc.render(request);
    ASSERT_TRUE(rendered.ok()) << rendered.error().message();
    copy = rendered.value();
    pixels = copy.copy_pixels();
  }

  ASSERT_TRUE(copy.valid());
  EXPECT_EQ(copy.copy_pixels(), pixels);

  auto locked = copy.lock();
  ASSERT_TRUE(locked.ok()) << locked.error().message();
  EXPECT_EQ(locked.value().data(), copy.lock().value().data());
}

TEST_F(BitmapLifetimeTest, EnforcesPerBitmapViewCap) {
  Document doc = open("hello.pdf");
  auto rendered = doc.render(RenderRequest::for_scale(0, 0.5f));
  ASSERT_TRUE(rendered.ok()) << rendered.error().message();
  RenderedBitmap bitmap = rendered.take();

  std::vector<PixelView> views;
  views.reserve(kMaxViewsPerBitmap);
  for (int i = 0; i < kMaxViewsPerBitmap; ++i) {
    auto locked = bitmap.lock();
    ASSERT_TRUE(locked.ok()) << "view " << i << ": "
                             << locked.error().message();
    views.push_back(locked.take());
  }

  auto extra = bitmap.lock();
  ASSERT_FALSE(extra.ok());
  EXPECT_EQ(extra.error().code(), docul_error::too_many_views);

  views.pop_back();
  auto recycled = bitmap.lock();
  ASSERT_TRUE(recycled.ok()) << recycled.error().message();
}

TEST_F(BitmapLifetimeTest, ViewsAreZeroCopy) {
  Document doc = open("hello.pdf");
  auto rendered = doc.render(RenderRequest::for_scale(0, 0.5f));
  ASSERT_TRUE(rendered.ok()) << rendered.error().message();

  auto first = rendered.value().lock();
  auto second = rendered.value().lock();
  ASSERT_TRUE(first.ok()) << first.error().message();
  ASSERT_TRUE(second.ok()) << second.error().message();
  EXPECT_EQ(first.value().data(), second.value().data());
}

TEST_F(BitmapLifetimeTest, DeferredDisposeQueueIsDrained) {
  Document doc = open("hello.pdf");
  const uint64_t before = DisposeQueue::instance().destroyed();

  {
    RenderRequest request = RenderRequest::for_scale(0, 0.5f);
    request.no_cache = true;
    auto rendered = doc.render(request);
    ASSERT_TRUE(rendered.ok()) << rendered.error().message();
  }

  EXPECT_EQ(DisposeQueue::instance().depth(), 0u);
  EXPECT_GT(DisposeQueue::instance().destroyed(), before);
}

TEST_F(BitmapLifetimeTest, InvalidBitmapOperationsFailCleanly) {
  RenderedBitmap empty;
  EXPECT_FALSE(empty.valid());
  EXPECT_TRUE(empty.copy_pixels().empty());

  auto locked = empty.lock();
  ASSERT_FALSE(locked.ok());
  EXPECT_EQ(locked.error().code(), docul_error::invalid_handle);

  auto rgba = empty.to_rgba();
  ASSERT_FALSE(rgba.ok());
  EXPECT_EQ(rgba.error().code(), docul_error::invalid_handle);
}

TEST_F(BitmapLifetimeTest, ConcurrentReadersAndHandleChurn) {
  Document doc = open("hello.pdf");
  std::atomic<int> failures{0};
  std::atomic<bool> stop{false};

  std::vector<std::thread> readers;
  readers.reserve(4);
  for (int t = 0; t < 4; ++t) {
    readers.emplace_back([&] {
      while (!stop.load(std::memory_order_relaxed)) {
        auto rendered = doc.render(RenderRequest::for_scale(0, 0.25f));
        if (!rendered.ok()) {
          failures.fetch_add(1);
          continue;
        }
        auto locked = rendered.value().lock();
        if (!locked.ok()) {
          failures.fetch_add(1);
          continue;
        }
        const PixelView& view = locked.value();
        // Touch every row so ASan catches a premature free.
        uint64_t sum = 0;
        for (int y = 0; y < view.height(); ++y) {
          sum += view.data()[static_cast<size_t>(y) * view.stride()];
        }
        (void)sum;
      }
    });
  }

  // Main thread churns handles/views while readers work.
  for (int i = 0; i < 50; ++i) {
    auto rendered = doc.render(RenderRequest::for_scale(0, 0.5f));
    ASSERT_TRUE(rendered.ok()) << rendered.error().message();
    auto locked = rendered.value().lock();
    ASSERT_TRUE(locked.ok()) << locked.error().message();
  }
  stop.store(true);
  for (std::thread& reader : readers) {
    reader.join();
  }
  EXPECT_EQ(failures.load(), 0);
}

}  // namespace
}  // namespace docul
