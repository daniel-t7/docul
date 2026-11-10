// error_test.cpp — FPDF error code → docul_error mapping.
#include <gtest/gtest.h>

#include "docul/error.hpp"

namespace docul {
namespace {

TEST(ErrorTest, MapsAllPdfiumErrorCodes) {
  EXPECT_EQ(map_pdfium_error(0, "ctx").code(), docul_error::unknown);
  EXPECT_EQ(map_pdfium_error(1, "ctx").code(), docul_error::unknown);
  EXPECT_EQ(map_pdfium_error(2, "ctx").code(), docul_error::file);
  EXPECT_EQ(map_pdfium_error(3, "ctx").code(), docul_error::format);
  EXPECT_EQ(map_pdfium_error(4, "ctx").code(), docul_error::password);
  EXPECT_EQ(map_pdfium_error(5, "ctx").code(), docul_error::security);
  EXPECT_EQ(map_pdfium_error(6, "ctx").code(), docul_error::page);
}

TEST(ErrorTest, MapsUnknownCodesToUnknown) {
  EXPECT_EQ(map_pdfium_error(99, "ctx").code(), docul_error::unknown);
  EXPECT_EQ(map_pdfium_error(0xDEADBEEF, "ctx").code(), docul_error::unknown);
}

TEST(ErrorTest, MessageContainsContextAndCode) {
  const Error err = map_pdfium_error(4, "FPDF_LoadDocument");
  EXPECT_NE(err.message().find("FPDF_LoadDocument"), std::string::npos);
  EXPECT_NE(err.message().find("4"), std::string::npos);
  EXPECT_FALSE(err.message().empty());
}

TEST(ErrorTest, ErrorCodesAreStable) {
  // These values are part of the future C ABI (implementation-plan §4.8) —
  // renumbering them is a breaking change.
  EXPECT_EQ(static_cast<int32_t>(docul_error::ok), 0);
  EXPECT_EQ(static_cast<int32_t>(docul_error::unknown), 1);
  EXPECT_EQ(static_cast<int32_t>(docul_error::file), 2);
  EXPECT_EQ(static_cast<int32_t>(docul_error::format), 3);
  EXPECT_EQ(static_cast<int32_t>(docul_error::password), 4);
  EXPECT_EQ(static_cast<int32_t>(docul_error::security), 5);
  EXPECT_EQ(static_cast<int32_t>(docul_error::page), 6);
  EXPECT_EQ(static_cast<int32_t>(docul_error::library_not_initialized), 100);
  EXPECT_EQ(static_cast<int32_t>(docul_error::invalid_handle), 101);
  EXPECT_EQ(static_cast<int32_t>(docul_error::invalid_argument), 102);
  EXPECT_EQ(static_cast<int32_t>(docul_error::out_of_memory), 103);
  EXPECT_EQ(static_cast<int32_t>(docul_error::page_out_of_range), 104);
  EXPECT_EQ(static_cast<int32_t>(docul_error::render_aborted), 105);
  EXPECT_EQ(static_cast<int32_t>(docul_error::too_many_views), 106);
}

}  // namespace
}  // namespace docul
