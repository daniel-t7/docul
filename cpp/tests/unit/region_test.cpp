// region_test.cpp — tile/region rendering equals a crop of the full render,
// including additional rotation, clamping and validation.
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "docul/document.hpp"

namespace docul {
namespace {

class RegionTest : public ::testing::Test {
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

// Compares the interior of `part` (skipping `inset` border pixels, where PDFium
// clip-edge antialiasing can legitimately differ) against `full` at (fx, fy).
void expect_matches_crop(const RenderedBitmap& full, int fx, int fy,
                         const RenderedBitmap& part, int inset = 2) {
  ASSERT_EQ(full.format(), PixelFormat::bgra);
  ASSERT_EQ(part.format(), PixelFormat::bgra);
  ASSERT_LE(fx + part.width(), full.width());
  ASSERT_LE(fy + part.height(), full.height());

  auto full_view = full.lock();
  auto part_view = part.lock();
  ASSERT_TRUE(full_view.ok()) << full_view.error().message();
  ASSERT_TRUE(part_view.ok()) << part_view.error().message();
  const PixelView& f = full_view.value();
  const PixelView& p = part_view.value();

  int mismatches = 0;
  for (int y = inset; y < p.height() - inset; ++y) {
    const uint8_t* frow = f.data() + static_cast<size_t>(fy + y) * f.stride();
    const uint8_t* prow = p.data() + static_cast<size_t>(y) * p.stride();
    for (int x = inset; x < p.width() - inset; ++x) {
      if (std::memcmp(frow + static_cast<size_t>(fx + x) * 4,
                      prow + static_cast<size_t>(x) * 4, 4) != 0) {
        ++mismatches;
      }
    }
  }
  EXPECT_EQ(mismatches, 0);
}

TEST_F(RegionTest, RegionMatchesFullRenderCrop) {
  Document doc = open("hello.pdf");

  auto full = doc.render(RenderRequest::for_scale(0, 2.0f));
  ASSERT_TRUE(full.ok()) << full.error().message();

  RegionRequest request;
  request.page_index = 0;
  request.region = RegionF{0.0f, 0.0f, 300.0f, 142.0f};
  request.scale = 2.0f;
  auto part = doc.render_region(request);
  ASSERT_TRUE(part.ok()) << part.error().message();

  EXPECT_EQ(part.value().width(), 600);
  EXPECT_EQ(part.value().height(), 284);
  expect_matches_crop(full.value(), 0, 0, part.value());
}

TEST_F(RegionTest, OffsetRegionMatchesCrop) {
  Document doc = open("hello.pdf");

  auto full = doc.render(RenderRequest::for_scale(0, 2.0f));
  ASSERT_TRUE(full.ok()) << full.error().message();

  RegionRequest request;
  request.page_index = 0;
  request.region = RegionF{50.0f, 20.0f, 300.0f, 142.0f};
  request.scale = 2.0f;
  auto part = doc.render_region(request);
  ASSERT_TRUE(part.ok()) << part.error().message();

  EXPECT_EQ(part.value().width(), 500);
  EXPECT_EQ(part.value().height(), 244);
  expect_matches_crop(full.value(), 100, 40, part.value());
}

TEST_F(RegionTest, RegionWithRotationMatchesRotatedCrop) {
  Document doc = open("hello.pdf");

  RenderRequest full_request = RenderRequest::for_scale(0, 2.0f);
  full_request.rotation = 90;
  auto full = doc.render(full_request);
  ASSERT_TRUE(full.ok()) << full.error().message();
  ASSERT_EQ(full.value().width(), 1684);
  ASSERT_EQ(full.value().height(), 1190);

  // Region is expressed in the rotated display space (842x595 points).
  RegionRequest request;
  request.page_index = 0;
  request.region = RegionF{100.0f, 50.0f, 300.0f, 142.0f};
  request.scale = 2.0f;
  request.rotation = 90;
  auto part = doc.render_region(request);
  ASSERT_TRUE(part.ok()) << part.error().message();

  EXPECT_EQ(part.value().width(), 400);
  EXPECT_EQ(part.value().height(), 184);
  expect_matches_crop(full.value(), 200, 100, part.value());
}

TEST_F(RegionTest, RegionIsClampedToPage) {
  Document doc = open("hello.pdf");

  auto full = doc.render(RenderRequest::for_scale(0, 2.0f));
  ASSERT_TRUE(full.ok()) << full.error().message();

  RegionRequest request;
  request.page_index = 0;
  request.region = RegionF{-50.0f, -50.0f, 100.0f, 100.0f};
  request.scale = 2.0f;
  auto part = doc.render_region(request);
  ASSERT_TRUE(part.ok()) << part.error().message();

  EXPECT_EQ(part.value().width(), 200);
  EXPECT_EQ(part.value().height(), 200);
  expect_matches_crop(full.value(), 0, 0, part.value());
}

TEST_F(RegionTest, RejectsInvalidRegions) {
  Document doc = open("hello.pdf");

  RegionRequest outside;
  outside.page_index = 0;
  outside.region = RegionF{1000.0f, 1000.0f, 1200.0f, 1200.0f};
  auto outside_result = doc.render_region(outside);
  ASSERT_FALSE(outside_result.ok());
  EXPECT_EQ(outside_result.error().code(), docul_error::invalid_argument);

  RegionRequest empty;
  empty.page_index = 0;
  empty.region = RegionF{100.0f, 100.0f, 100.0f, 200.0f};
  auto empty_result = doc.render_region(empty);
  ASSERT_FALSE(empty_result.ok());
  EXPECT_EQ(empty_result.error().code(), docul_error::invalid_argument);

  RegionRequest nan_region;
  nan_region.page_index = 0;
  nan_region.region =
      RegionF{0.0f, 0.0f, std::nanf(""), 100.0f};
  auto nan_result = doc.render_region(nan_region);
  ASSERT_FALSE(nan_result.ok());
  EXPECT_EQ(nan_result.error().code(), docul_error::invalid_argument);

  RegionRequest bad_scale;
  bad_scale.page_index = 0;
  bad_scale.region = RegionF{0.0f, 0.0f, 100.0f, 100.0f};
  bad_scale.scale = 0.0f;
  auto scale_result = doc.render_region(bad_scale);
  ASSERT_FALSE(scale_result.ok());
  EXPECT_EQ(scale_result.error().code(), docul_error::invalid_argument);

  RegionRequest bad_page;
  bad_page.page_index = 5;
  bad_page.region = RegionF{0.0f, 0.0f, 100.0f, 100.0f};
  auto page_result = doc.render_region(bad_page);
  ASSERT_FALSE(page_result.ok());
  EXPECT_EQ(page_result.error().code(), docul_error::page_out_of_range);
}

TEST_F(RegionTest, RegionSupportsRgba) {
  Document doc = open("hello.pdf");

  RegionRequest request;
  request.page_index = 0;
  request.region = RegionF{0.0f, 0.0f, 200.0f, 100.0f};
  request.scale = 2.0f;
  request.format = PixelFormat::rgba;
  auto part = doc.render_region(request);
  ASSERT_TRUE(part.ok()) << part.error().message();
  EXPECT_EQ(part.value().format(), PixelFormat::rgba);
  EXPECT_EQ(part.value().width(), 400);
  EXPECT_EQ(part.value().height(), 200);
}

TEST_F(RegionTest, RegionClampsAbsurdScale) {
  Document doc = open("hello.pdf");

  RegionRequest request;
  request.page_index = 0;
  request.region = RegionF{0.0f, 0.0f, 595.0f, 842.0f};
  request.scale = 1000.0f;
  auto part = doc.render_region(request);
  ASSERT_TRUE(part.ok()) << part.error().message();

  EXPECT_LE(part.value().width(), 8192);
  EXPECT_LE(part.value().height(), 8192);
  EXPECT_LE(static_cast<int64_t>(part.value().width()) * part.value().height(),
            16'000'000);
}

}  // namespace
}  // namespace docul
