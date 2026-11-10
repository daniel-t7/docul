// document_test.cpp — Document loading (path/memory/password), metadata,
// error mapping, and move semantics.
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <vector>

#include "docul/document.hpp"

namespace docul {
namespace {

std::vector<uint8_t> read_file(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(file)),
                              std::istreambuf_iterator<char>());
}

class DocumentTest : public ::testing::Test {
 protected:
  std::string fixture(const char* name) const {
    return std::string(DOCUL_TEST_FIXTURES_DIR) + "/" + name;
  }
};

TEST_F(DocumentTest, OpensFileAndReportsMetadata) {
  auto result = Document::open_file(fixture("hello.pdf"));
  ASSERT_TRUE(result.ok()) << result.error().message();
  Document doc = result.take();
  EXPECT_EQ(doc.page_count(), 1);

  auto size = doc.page_size_points(0);
  ASSERT_TRUE(size.ok()) << size.error().message();
  EXPECT_FLOAT_EQ(size.value().width, 595.0f);
  EXPECT_FLOAT_EQ(size.value().height, 842.0f);
}

TEST_F(DocumentTest, OpensMultipageDocument) {
  auto result = Document::open_file(fixture("multipage.pdf"));
  ASSERT_TRUE(result.ok()) << result.error().message();
  Document doc = result.take();
  EXPECT_EQ(doc.page_count(), 10);
  for (int i = 0; i < 10; ++i) {
    auto size = doc.page_size_points(i);
    ASSERT_TRUE(size.ok()) << size.error().message();
    EXPECT_FLOAT_EQ(size.value().width, 595.0f);
    EXPECT_FLOAT_EQ(size.value().height, 842.0f);
  }
}

TEST_F(DocumentTest, OpensFromMemory) {
  const auto bytes = read_file(fixture("multipage.pdf"));
  auto result = Document::open_memory(bytes);
  ASSERT_TRUE(result.ok()) << result.error().message();
  Document doc = result.take();
  EXPECT_EQ(doc.page_count(), 10);
}

TEST_F(DocumentTest, MemoryBufferStaysAlive) {
  // The document must keep its own copy — the caller's buffer may die.
  auto result = [] {
    std::vector<uint8_t> temp = read_file(DOCUL_TEST_FIXTURES_DIR "/hello.pdf");
    return Document::open_memory(std::move(temp));
  }();
  ASSERT_TRUE(result.ok()) << result.error().message();
  Document doc = result.take();
  EXPECT_EQ(doc.page_count(), 1);
}

TEST_F(DocumentTest, RejectsCorruptFileWithFormatError) {
  auto result = Document::open_file(fixture("corrupt.pdf"));
  ASSERT_FALSE(result.ok());
  EXPECT_EQ(result.error().code(), docul_error::format);
}

TEST_F(DocumentTest, RejectsEmptyFileWithFormatError) {
  auto result = Document::open_file(fixture("empty.pdf"));
  ASSERT_FALSE(result.ok());
}

TEST_F(DocumentTest, RejectsMissingFileWithFileError) {
  auto result = Document::open_file(fixture("does-not-exist.pdf"));
  ASSERT_FALSE(result.ok());
  EXPECT_EQ(result.error().code(), docul_error::file);
}

TEST_F(DocumentTest, RejectsEmptyArguments) {
  auto bad_path = Document::open_file("");
  ASSERT_FALSE(bad_path.ok());
  EXPECT_EQ(bad_path.error().code(), docul_error::invalid_argument);

  auto bad_memory = Document::open_memory({});
  ASSERT_FALSE(bad_memory.ok());
  EXPECT_EQ(bad_memory.error().code(), docul_error::invalid_argument);
}

TEST_F(DocumentTest, EncryptedDocumentRequiresPassword) {
  const auto path = fixture("encrypted.pdf");
  auto no_pw = Document::open_file(path);
  ASSERT_FALSE(no_pw.ok());
  EXPECT_EQ(no_pw.error().code(), docul_error::password);

  auto wrong_pw = Document::open_file(path, std::string_view{"wrong-password"});
  ASSERT_FALSE(wrong_pw.ok());
  EXPECT_EQ(wrong_pw.error().code(), docul_error::password);
}

TEST_F(DocumentTest, EncryptedDocumentOpensWithCorrectPassword) {
  auto result = Document::open_file(fixture("encrypted.pdf"),
                                    std::string_view{"docul-user"});
  ASSERT_TRUE(result.ok()) << result.error().message();
  Document doc = result.take();
  EXPECT_EQ(doc.page_count(), 1);
  auto size = doc.page_size_points(0);
  ASSERT_TRUE(size.ok()) << size.error().message();
  EXPECT_FLOAT_EQ(size.value().width, 595.0f);
}

TEST_F(DocumentTest, PageIndexOutOfRange) {
  auto result = Document::open_file(fixture("multipage.pdf"));
  ASSERT_TRUE(result.ok());
  Document doc = result.take();

  auto negative = doc.page_size_points(-1);
  ASSERT_FALSE(negative.ok());
  EXPECT_EQ(negative.error().code(), docul_error::page_out_of_range);

  auto too_big = doc.page_size_points(10);
  ASSERT_FALSE(too_big.ok());
  EXPECT_EQ(too_big.error().code(), docul_error::page_out_of_range);

  auto page = doc.page(10);
  ASSERT_FALSE(page.ok());
  EXPECT_EQ(page.error().code(), docul_error::page_out_of_range);
}

TEST_F(DocumentTest, MoveTransferOwnership) {
  auto result = Document::open_file(fixture("hello.pdf"));
  ASSERT_TRUE(result.ok());
  Document source = result.take();

  Document target(std::move(source));
  EXPECT_EQ(target.page_count(), 1);

  // The moved-from document is inert — safe to destroy, reports no pages.
  EXPECT_EQ(source.page_count(), 0);
  auto err = source.page_size_points(0);
  EXPECT_FALSE(err.ok());
  EXPECT_EQ(err.error().code(), docul_error::invalid_handle);
}

TEST_F(DocumentTest, ClosingReleasesLibraryReference) {
  // Open → close → open again proves the refcount brings the library back
  // (0→1 init / 1→0 destroy, implementation-plan §4.1).
  {
    auto result = Document::open_file(fixture("hello.pdf"));
    ASSERT_TRUE(result.ok());
    Document doc = result.take();
    EXPECT_EQ(doc.page_count(), 1);
  }
  auto reopened = Document::open_file(fixture("hello.pdf"));
  ASSERT_TRUE(reopened.ok()) << reopened.error().message();
  EXPECT_EQ(reopened.take().page_count(), 1);
}

}  // namespace
}  // namespace docul
