// render_test.cpp — rendering geometry, rotation, target sizes, safety clamps,
// background fill and BGRA/RGBA conversion.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "docul/document.hpp"

namespace docul {
namespace {

class RenderTest : public ::testing::Test {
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

struct Quadrants {
  int top = 0;
  int bottom = 0;
  int left = 0;
  int right = 0;
};

// Counts dark pixels per half-plane. PDF text is black on a white background,
// so this reveals orientation without depending on exact glyph shapes.
Quadrants dark_quadrants(const RenderedBitmap& bitmap) {
  Quadrants quadrants;
  auto view = bitmap.lock();
  if (!view.ok()) {
    ADD_FAILURE() << view.error().message();
    return quadrants;
  }
  const PixelView& pixels = view.value();
  for (int y = 0; y < pixels.height(); ++y) {
    const uint8_t* row = pixels.data() + static_cast<size_t>(y) * pixels.stride();
    for (int x = 0; x < pixels.width(); ++x) {
      const uint8_t* p = row + static_cast<size_t>(x) * 4;
      if (p[0] < 128) {  // BGRA: blue channel is a good luminance proxy
        (y < pixels.height() / 2 ? quadrants.top : quadrants.bottom)++;
        (x < pixels.width() / 2 ? quadrants.left : quadrants.right)++;
      }
    }
  }
  return quadrants;
}

TEST_F(RenderTest, RendersAtScaleOne) {
  Document doc = open("hello.pdf");
  auto result = doc.render(RenderRequest::for_scale(0, 1.0f));
  ASSERT_TRUE(result.ok()) << result.error().message();
  const RenderedBitmap& bitmap = result.value();

  EXPECT_TRUE(bitmap.valid());
  EXPECT_EQ(bitmap.width(), 595);
  EXPECT_EQ(bitmap.height(), 842);
  EXPECT_EQ(bitmap.format(), PixelFormat::bgra);
  EXPECT_EQ(bitmap.source(), ThumbnailSource::rendered);
  EXPECT_GE(bitmap.stride(), bitmap.width() * 4);
  EXPECT_EQ(bitmap.byte_size(),
            static_cast<size_t>(bitmap.stride()) * bitmap.height());
}

TEST_F(RenderTest, BackgroundIsOpaqueWhite) {
  Document doc = open("hello.pdf");
  auto result = doc.render(RenderRequest::for_scale(0, 1.0f));
  ASSERT_TRUE(result.ok()) << result.error().message();
  const RenderedBitmap& bitmap = result.value();

  auto view = bitmap.lock();
  ASSERT_TRUE(view.ok()) << view.error().message();
  const PixelView& pixels = view.value();
  // Bottom-right corner is far away from the single text line.
  const uint8_t* corner =
      pixels.data() + static_cast<size_t>(pixels.height() - 1) * pixels.stride() +
      static_cast<size_t>(pixels.width() - 1) * 4;
  EXPECT_EQ(corner[0], 255);
  EXPECT_EQ(corner[1], 255);
  EXPECT_EQ(corner[2], 255);
  EXPECT_EQ(corner[3], 255);
}

TEST_F(RenderTest, RendersPageContent) {
  Document doc = open("hello.pdf");
  auto result = doc.render(RenderRequest::for_scale(0, 1.0f));
  ASSERT_TRUE(result.ok()) << result.error().message();

  const Quadrants quadrants = dark_quadrants(result.value());
  EXPECT_GT(quadrants.top, 0);  // text sits at the top-left in display space
  EXPECT_GT(quadrants.left, 0);
  EXPECT_EQ(quadrants.bottom, 0);
  EXPECT_EQ(quadrants.right, 0);
}

TEST_F(RenderTest, AppliesAdditionalRotation) {
  Document doc = open("hello.pdf");

  struct Case {
    int rotation;
    int width;
    int height;
    bool top;
    bool bottom;
    bool left;
    bool right;
  };
  const Case cases[] = {
      {0, 595, 842, true, false, true, false},
      {90, 842, 595, true, false, false, true},
      {180, 595, 842, false, true, false, true},
      {270, 842, 595, false, true, true, false},
  };

  for (const Case& c : cases) {
    RenderRequest request = RenderRequest::for_scale(0, 1.0f);
    request.rotation = c.rotation;
    auto result = doc.render(request);
    ASSERT_TRUE(result.ok()) << c.rotation << ": " << result.error().message();
    const RenderedBitmap& bitmap = result.value();
    EXPECT_EQ(bitmap.width(), c.width) << "rotation " << c.rotation;
    EXPECT_EQ(bitmap.height(), c.height) << "rotation " << c.rotation;

    const Quadrants quadrants = dark_quadrants(bitmap);
    EXPECT_EQ(quadrants.top > 0, c.top) << "rotation " << c.rotation;
    EXPECT_EQ(quadrants.bottom > 0, c.bottom) << "rotation " << c.rotation;
    EXPECT_EQ(quadrants.left > 0, c.left) << "rotation " << c.rotation;
    EXPECT_EQ(quadrants.right > 0, c.right) << "rotation " << c.rotation;
  }
}

TEST_F(RenderTest, IntrinsicRotationIsComposed) {
  // landscape-rotated.pdf has /Rotate 90, so its intrinsic display size is
  // 842x595. Additional rotation 0 keeps that; 90 swaps it back.
  Document doc = open("landscape-rotated.pdf");
  auto result = doc.render(RenderRequest::for_scale(0, 1.0f));
  ASSERT_TRUE(result.ok()) << result.error().message();
  EXPECT_EQ(result.value().width(), 842);
  EXPECT_EQ(result.value().height(), 595);

  RenderRequest request = RenderRequest::for_scale(0, 1.0f);
  request.rotation = 90;
  auto rotated = doc.render(request);
  ASSERT_TRUE(rotated.ok()) << rotated.error().message();
  EXPECT_EQ(rotated.value().width(), 595);
  EXPECT_EQ(rotated.value().height(), 842);
}

TEST_F(RenderTest, ScalesOutput) {
  Document doc = open("hello.pdf");
  auto result = doc.render(RenderRequest::for_scale(0, 2.0f));
  ASSERT_TRUE(result.ok()) << result.error().message();
  EXPECT_EQ(result.value().width(), 1190);
  EXPECT_EQ(result.value().height(), 1684);
}

TEST_F(RenderTest, TargetSizeDerivesMissingDimension) {
  Document doc = open("hello.pdf");
  auto result = doc.render(RenderRequest::for_target_size(0, 300, 0));
  ASSERT_TRUE(result.ok()) << result.error().message();
  EXPECT_EQ(result.value().width(), 300);
  // 842 * 300 / 595 = 424.54 -> 425
  EXPECT_EQ(result.value().height(), 425);
}

TEST_F(RenderTest, TargetSizeFitsSquareBox) {
  Document doc = open("hello.pdf");
  auto result = doc.render(RenderRequest::for_target_size(0, 200, 200));
  ASSERT_TRUE(result.ok()) << result.error().message();
  // Portrait page: height fills the box, width follows the aspect ratio.
  EXPECT_EQ(result.value().height(), 200);
  EXPECT_EQ(result.value().width(), 141);
}

TEST_F(RenderTest, RejectsDegenerateRequests) {
  Document doc = open("hello.pdf");

  auto zero_scale = doc.render(RenderRequest::for_scale(0, 0.0f));
  ASSERT_FALSE(zero_scale.ok());
  EXPECT_EQ(zero_scale.error().code(), docul_error::invalid_argument);

  auto negative_scale = doc.render(RenderRequest::for_scale(0, -1.0f));
  ASSERT_FALSE(negative_scale.ok());
  EXPECT_EQ(negative_scale.error().code(), docul_error::invalid_argument);

  auto empty_target = doc.render(RenderRequest::for_target_size(0, 0, 0));
  ASSERT_FALSE(empty_target.ok());
  EXPECT_EQ(empty_target.error().code(), docul_error::invalid_argument);

  RenderRequest odd_rotation = RenderRequest::for_scale(0, 1.0f);
  odd_rotation.rotation = 45;
  auto bad_rotation = doc.render(odd_rotation);
  ASSERT_FALSE(bad_rotation.ok());
  EXPECT_EQ(bad_rotation.error().code(), docul_error::invalid_argument);

  auto out_of_range = doc.render(RenderRequest::for_scale(1, 1.0f));
  ASSERT_FALSE(out_of_range.ok());
  EXPECT_EQ(out_of_range.error().code(), docul_error::page_out_of_range);

  auto negative_index = doc.render(RenderRequest::for_scale(-1, 1.0f));
  ASSERT_FALSE(negative_index.ok());
  EXPECT_EQ(negative_index.error().code(), docul_error::page_out_of_range);
}

TEST_F(RenderTest, MovedFromDocumentRejectsRender) {
  auto opened = Document::open_file(std::string(DOCUL_TEST_FIXTURES_DIR) +
                                    "/hello.pdf");
  ASSERT_TRUE(opened.ok()) << opened.error().message();
  Document doc = opened.take();
  Document moved = std::move(doc);

  auto result = doc.render(RenderRequest::for_scale(0, 1.0f));
  ASSERT_FALSE(result.ok());
  EXPECT_EQ(result.error().code(), docul_error::invalid_handle);

  EXPECT_TRUE(moved.render(RenderRequest::for_scale(0, 1.0f)).ok());
}

TEST_F(RenderTest, ClampsAbsurdZoom) {
  Document doc = open("hello.pdf");
  auto result = doc.render(RenderRequest::for_scale(0, 1000.0f));
  ASSERT_TRUE(result.ok()) << result.error().message();
  const RenderedBitmap& bitmap = result.value();

  EXPECT_LE(bitmap.width(), 8192);
  EXPECT_LE(bitmap.height(), 8192);
  EXPECT_LE(static_cast<int64_t>(bitmap.width()) * bitmap.height(),
            16'000'000);
  EXPECT_GT(bitmap.width(), 0);
  EXPECT_GT(bitmap.height(), 0);
}

TEST_F(RenderTest, RgbaConversionSwizzlesChannels) {
  Document doc = open("hello.pdf");

  auto bgra = doc.render(RenderRequest::for_scale(0, 1.0f));
  ASSERT_TRUE(bgra.ok()) << bgra.error().message();

  RenderRequest request = RenderRequest::for_scale(0, 1.0f);
  request.format = PixelFormat::rgba;
  auto rgba = doc.render(request);
  ASSERT_TRUE(rgba.ok()) << rgba.error().message();

  const RenderedBitmap& bgra_bitmap = bgra.value();
  const RenderedBitmap& rgba_bitmap = rgba.value();
  ASSERT_EQ(rgba_bitmap.format(), PixelFormat::rgba);
  ASSERT_EQ(bgra_bitmap.width(), rgba_bitmap.width());
  ASSERT_EQ(bgra_bitmap.height(), rgba_bitmap.height());

  auto bgra_view = bgra_bitmap.lock();
  auto rgba_view = rgba_bitmap.lock();
  ASSERT_TRUE(bgra_view.ok()) << bgra_view.error().message();
  ASSERT_TRUE(rgba_view.ok()) << rgba_view.error().message();
  const PixelView& b = bgra_view.value();
  const PixelView& r = rgba_view.value();

  for (int y = 0; y < b.height(); ++y) {
    const uint8_t* bp = b.data() + static_cast<size_t>(y) * b.stride();
    const uint8_t* rp = r.data() + static_cast<size_t>(y) * r.stride();
    for (int x = 0; x < b.width(); ++x) {
      const uint8_t* bpx = bp + static_cast<size_t>(x) * 4;
      const uint8_t* rpx = rp + static_cast<size_t>(x) * 4;
      ASSERT_EQ(rpx[0], bpx[2]) << "pixel " << x << "," << y;
      ASSERT_EQ(rpx[1], bpx[1]) << "pixel " << x << "," << y;
      ASSERT_EQ(rpx[2], bpx[0]) << "pixel " << x << "," << y;
      ASSERT_EQ(rpx[3], bpx[3]) << "pixel " << x << "," << y;
    }
  }
}

TEST_F(RenderTest, RgbaRequestIsIdempotent) {
  Document doc = open("hello.pdf");
  RenderRequest request = RenderRequest::for_scale(0, 1.0f);
  request.format = PixelFormat::rgba;
  auto rgba = doc.render(request);
  ASSERT_TRUE(rgba.ok()) << rgba.error().message();

  auto again = rgba.value().to_rgba();
  ASSERT_TRUE(again.ok()) << again.error().message();
  EXPECT_EQ(again.value().format(), PixelFormat::rgba);
  EXPECT_EQ(again.value().copy_pixels(), rgba.value().copy_pixels());
}

}  // namespace
}  // namespace docul
