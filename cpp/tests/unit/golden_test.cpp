// golden_test.cpp — pixel-determinism goldens (implementation-plan §8).
//
// We hash tightly packed pixels (stride removed) with SHA-256 and compare
// against committed `.sha` files. Regenerate intentionally with:
//
//   DOCUL_UPDATE_GOLDENS=1 ./build/debug/tests/docul_unit_tests \
//       --gtest_filter='GoldenTest.*'
//
// The pinned PDFium version makes these stable across runs; the files are
// regenerated when the pinned binary changes.
#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "docul/document.hpp"
#include "sha256.hpp"

namespace docul {
namespace {

class GoldenTest : public ::testing::Test {
 protected:
  Document open(const char* fixture) {
    auto result = Document::open_file(std::string(DOCUL_TEST_FIXTURES_DIR) +
                                      "/" + fixture);
    if (!result.ok()) {
      ADD_FAILURE() << "failed to open fixture: " << result.error().message();
    }
    return result.take();
  }

  static std::string golden_path(const std::string& name) {
    return std::string(DOCUL_TEST_GOLDEN_DIR) + "/" + name + ".sha";
  }

  static void check_golden(const std::string& name,
                           const RenderedBitmap& bitmap) {
    const std::vector<uint8_t> pixels = bitmap.copy_pixels();
    ASSERT_FALSE(pixels.empty());
    const std::string actual =
        docul_test::Sha256::hex(pixels.data(), pixels.size());
    const std::string path = golden_path(name);

    if (std::getenv("DOCUL_UPDATE_GOLDENS") != nullptr) {
      std::filesystem::create_directories(DOCUL_TEST_GOLDEN_DIR);
      std::ofstream out(path, std::ios::trunc);
      ASSERT_TRUE(out) << "cannot write " << path;
      out << actual << "\n";
      GTEST_LOG_(INFO) << "updated golden " << path << " = " << actual;
      return;
    }

    std::ifstream in(path);
    ASSERT_TRUE(in) << "missing golden " << path
                    << " (regenerate with DOCUL_UPDATE_GOLDENS=1)";
    std::string expected;
    std::getline(in, expected);
    EXPECT_EQ(actual, expected)
        << "golden mismatch for " << name
        << " (if PDFium was re-pinned, regenerate the goldens)";
  }
};

TEST_F(GoldenTest, Hello1xBgra) {
  Document doc = open("hello.pdf");
  auto result = doc.render(RenderRequest::for_scale(0, 1.0f));
  ASSERT_TRUE(result.ok()) << result.error().message();
  check_golden("hello_1x_bgra", result.value());
}

TEST_F(GoldenTest, Hello2xBgra) {
  Document doc = open("hello.pdf");
  auto result = doc.render(RenderRequest::for_scale(0, 2.0f));
  ASSERT_TRUE(result.ok()) << result.error().message();
  check_golden("hello_2x_bgra", result.value());
}

TEST_F(GoldenTest, Hello2xRotated90Bgra) {
  Document doc = open("hello.pdf");
  RenderRequest request = RenderRequest::for_scale(0, 2.0f);
  request.rotation = 90;
  auto result = doc.render(request);
  ASSERT_TRUE(result.ok()) << result.error().message();
  check_golden("hello_2x_rot90_bgra", result.value());
}

TEST_F(GoldenTest, Hello1xRgba) {
  Document doc = open("hello.pdf");
  RenderRequest request = RenderRequest::for_scale(0, 1.0f);
  request.format = PixelFormat::rgba;
  auto result = doc.render(request);
  ASSERT_TRUE(result.ok()) << result.error().message();
  check_golden("hello_1x_rgba", result.value());
}

TEST_F(GoldenTest, LandscapeRotated1xBgra) {
  Document doc = open("landscape-rotated.pdf");
  auto result = doc.render(RenderRequest::for_scale(0, 1.0f));
  ASSERT_TRUE(result.ok()) << result.error().message();
  check_golden("landscape_rotated_1x_bgra", result.value());
}

TEST_F(GoldenTest, MultipagePage3Bgra) {
  Document doc = open("multipage.pdf");
  auto result = doc.render(RenderRequest::for_scale(3, 1.0f));
  ASSERT_TRUE(result.ok()) << result.error().message();
  check_golden("multipage_page3_1x_bgra", result.value());
}

TEST_F(GoldenTest, EmbeddedThumbnailBgra) {
  Document doc = open("thumbnail.pdf");
  auto result = doc.render_thumbnail(0);
  ASSERT_TRUE(result.ok()) << result.error().message();
  check_golden("thumbnail_embedded_bgra", result.value().bitmap);
}

}  // namespace
}  // namespace docul
