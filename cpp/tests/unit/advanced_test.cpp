#include "docul/advanced.hpp"
#include "docul/document.hpp"

#include <gtest/gtest.h>

#include <string>

#ifndef DOCUL_TEST_FIXTURES_DIR
#define DOCUL_TEST_FIXTURES_DIR "fixtures"
#endif

namespace {

TEST(AdvancedTest, ExtractsAndSearchesText) {
  auto document = docul::Document::open_file(
      std::string(DOCUL_TEST_FIXTURES_DIR) + "/hello.pdf");
  ASSERT_TRUE(document);
  auto text = docul::extract_text(document.value(), 0);
  ASSERT_TRUE(text);
  EXPECT_FALSE(text.value().empty());
  auto matches = docul::find_text(document.value(), 0, "Hello");
  ASSERT_TRUE(matches);
  EXPECT_FALSE(matches.value().empty());
}

TEST(AdvancedTest, RejectsEmptySearch) {
  auto document = docul::Document::open_file(
      std::string(DOCUL_TEST_FIXTURES_DIR) + "/hello.pdf");
  ASSERT_TRUE(document);
  auto matches = docul::find_text(document.value(), 0, "");
  ASSERT_FALSE(matches);
  EXPECT_EQ(matches.error().code(), docul::docul_error::invalid_argument);
}

TEST(AdvancedTest, EnumeratesLinks) {
  auto document = docul::Document::open_file(
      std::string(DOCUL_TEST_FIXTURES_DIR) + "/hello.pdf");
  ASSERT_TRUE(document);
  auto links = docul::enumerate_links(document.value(), 0);
  ASSERT_TRUE(links);
}

TEST(AdvancedTest, ProgressiveRenderCanBeCancelled) {
  auto document = docul::Document::open_file(
      std::string(DOCUL_TEST_FIXTURES_DIR) + "/hello.pdf");
  ASSERT_TRUE(document);
  auto rendered = docul::render_progressive(
      document.value(), docul::RenderRequest::for_scale(0, 1.0f),
      [] { return true; });
  ASSERT_FALSE(rendered);
  EXPECT_EQ(rendered.error().code(), docul::docul_error::render_aborted);
}

}  // namespace
