// thumbnail_test.cpp — embedded /Thumb fast path, rendered fallback, source
// tagging, target-size math and validation.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "docul/document.hpp"

namespace docul {
namespace {

class ThumbnailTest : public ::testing::Test {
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

TEST_F(ThumbnailTest, PrefersEmbeddedThumbnail) {
  Document doc = open("thumbnail.pdf");
  auto result = doc.render_thumbnail(0);
  ASSERT_TRUE(result.ok()) << result.error().message();
  const Thumbnail& thumbnail = result.value();

  EXPECT_EQ(thumbnail.source, ThumbnailSource::embedded);
  EXPECT_EQ(thumbnail.bitmap.source(), ThumbnailSource::embedded);
  EXPECT_EQ(thumbnail.bitmap.width(), 16);
  EXPECT_EQ(thumbnail.bitmap.height(), 16);
  EXPECT_EQ(thumbnail.bitmap.format(), PixelFormat::bgra);
}

TEST_F(ThumbnailTest, EmbeddedThumbnailHasImageContent) {
  Document doc = open("thumbnail.pdf");
  auto result = doc.render_thumbnail(0);
  ASSERT_TRUE(result.ok()) << result.error().message();

  auto view = result.value().bitmap.lock();
  ASSERT_TRUE(view.ok()) << view.error().message();
  const PixelView& pixels = view.value();
  const uint8_t* center =
      pixels.data() + static_cast<size_t>(8) * pixels.stride() +
      static_cast<size_t>(8) * 4;
  // The fixture is a 16x16 gradient; the centre is not white.
  EXPECT_FALSE(center[0] == 255 && center[1] == 255 && center[2] == 255);
  EXPECT_EQ(center[3], 255);
}

TEST_F(ThumbnailTest, FallsBackToRenderedThumbnail) {
  Document doc = open("hello.pdf");
  auto result = doc.render_thumbnail(0);
  ASSERT_TRUE(result.ok()) << result.error().message();
  const Thumbnail& thumbnail = result.value();

  EXPECT_EQ(thumbnail.source, ThumbnailSource::rendered);
  EXPECT_EQ(thumbnail.bitmap.source(), ThumbnailSource::rendered);
  // Default max edge 256; portrait page => height is the longest side.
  EXPECT_EQ(thumbnail.bitmap.height(), 256);
  EXPECT_EQ(thumbnail.bitmap.width(), 181);
}

TEST_F(ThumbnailTest, RespectsMaxEdge) {
  Document doc = open("hello.pdf");
  auto result = doc.render_thumbnail(0, 128);
  ASSERT_TRUE(result.ok()) << result.error().message();
  EXPECT_EQ(result.value().bitmap.height(), 128);
  EXPECT_EQ(result.value().bitmap.width(), 90);
}

TEST_F(ThumbnailTest, SupportsRgba) {
  Document doc = open("hello.pdf");
  auto result = doc.render_thumbnail(0, 64, PixelFormat::rgba);
  ASSERT_TRUE(result.ok()) << result.error().message();
  EXPECT_EQ(result.value().bitmap.format(), PixelFormat::rgba);
  EXPECT_EQ(result.value().bitmap.height(), 64);
}

TEST_F(ThumbnailTest, RejectsInvalidArguments) {
  Document doc = open("hello.pdf");

  auto zero_edge = doc.render_thumbnail(0, 0);
  ASSERT_FALSE(zero_edge.ok());
  EXPECT_EQ(zero_edge.error().code(), docul_error::invalid_argument);

  auto bad_page = doc.render_thumbnail(7);
  ASSERT_FALSE(bad_page.ok());
  EXPECT_EQ(bad_page.error().code(), docul_error::page_out_of_range);

  auto bad_format = doc.render_thumbnail(0, 64, static_cast<PixelFormat>(99));
  ASSERT_FALSE(bad_format.ok());
  EXPECT_EQ(bad_format.error().code(), docul_error::invalid_argument);
}

TEST_F(ThumbnailTest, MovedFromDocumentRejectsThumbnail) {
  auto opened = Document::open_file(std::string(DOCUL_TEST_FIXTURES_DIR) +
                                    "/hello.pdf");
  ASSERT_TRUE(opened.ok()) << opened.error().message();
  Document doc = opened.take();
  Document moved = std::move(doc);

  auto result = doc.render_thumbnail(0);
  ASSERT_FALSE(result.ok());
  EXPECT_EQ(result.error().code(), docul_error::invalid_handle);

  EXPECT_TRUE(moved.render_thumbnail(0).ok());
}

}  // namespace
}  // namespace docul
