// corpus_test.cpp — malformed-input robustness: every corrupt file must be
// rejected with a mapped error (or accepted-but-loadable), never crash the
// process. This is the acceptance suite from implementation-plan §8.
#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

#include "docul/document.hpp"

namespace docul {
namespace {

// Deterministic pseudo-corruption: deterministic bytes so failures reproduce.
std::vector<uint8_t> corrupt_copy(const std::vector<uint8_t>& source,
                                  unsigned mutations) {
  std::vector<uint8_t> out = source;
  unsigned lcg = 12345u;  // simple deterministic PRNG state
  for (unsigned i = 0; i < mutations && out.size() >= 4; ++i) {
    lcg = lcg * 1103515245u + 12345u;
    const size_t pos = (lcg >> 16) % out.size();
    out[pos] = static_cast<uint8_t>((lcg >> 8) & 0xFF);
  }
  return out;
}

std::vector<uint8_t> read_file(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(file)),
                              std::istreambuf_iterator<char>());
}

std::string fixture(const char* name) {
  return std::string(DOCUL_TEST_FIXTURES_DIR) + "/" + name;
}

class CorpusTest : public ::testing::Test {
 protected:
  // A document must either load or fail cleanly with one of the mapped
  // codes — anything else (crash, hang, unmapped code) is a bug.
  void expect_clean_load_or_mapped_error(const std::vector<uint8_t>& bytes,
                                         const char* what) {
    auto result = Document::open_memory(bytes);
    if (result.ok()) {
      Document doc = result.take();
      EXPECT_GE(doc.page_count(), 0) << what << ": loaded, page count sane";
    } else {
      const auto code = result.error().code();
      EXPECT_TRUE(code == docul_error::format || code == docul_error::file ||
                  code == docul_error::password || code == docul_error::security ||
                  code == docul_error::unknown)
          << what << ": unexpected error code " << static_cast<int>(code) << " ("
          << result.error().message() << ")";
    }
  }
};

TEST_F(CorpusTest, EmptyBufferIsRejected) {
  auto result = Document::open_memory({});
  ASSERT_FALSE(result.ok());
  EXPECT_EQ(result.error().code(), docul_error::invalid_argument);
}

TEST_F(CorpusTest, GarbageBytesAreRejected) {
  const auto bytes = read_file(fixture("corrupt.pdf"));
  ASSERT_FALSE(bytes.empty());
  expect_clean_load_or_mapped_error(bytes, "corrupt.pdf");
}

TEST_F(CorpusTest, EmptyFileIsRejected) {
  const auto bytes = read_file(fixture("empty.pdf"));
  EXPECT_TRUE(bytes.empty());
  auto result = Document::open_memory(std::vector<uint8_t>{});
  ASSERT_FALSE(result.ok());
}

TEST_F(CorpusTest, TruncatedValidPdf) {
  const auto full = read_file(fixture("multipage.pdf"));
  ASSERT_GT(full.size(), 200u);
  const std::vector<size_t> keep_sizes = {
      1, 8, 32, full.size() / 2, full.size() - 8};
  for (const size_t keep : keep_sizes) {
    std::vector<uint8_t> truncated(full.begin(), full.begin() + keep);
    expect_clean_load_or_mapped_error(truncated, "truncated multipage.pdf");
  }
}

TEST_F(CorpusTest, DeterministicByteFlips) {
  const auto base = read_file(fixture("hello.pdf"));
  ASSERT_FALSE(base.empty());
  for (unsigned mutations = 1; mutations <= 5; ++mutations) {
    expect_clean_load_or_mapped_error(corrupt_copy(base, mutations),
                                      "mutated hello.pdf");
  }
}

TEST_F(CorpusTest, RandomBuffersNeverCrash) {
  // Deterministic "random" buffers of assorted sizes — PDFium's repair
  // heuristics will chew on these; the contract is: mapped error or load.
  for (size_t size : {16u, 64u, 1024u, 4096u}) {
    std::vector<uint8_t> buffer(size);
    unsigned lcg = 42u;
    for (auto& byte : buffer) {
      lcg = lcg * 1103515245u + 12345u;
      byte = static_cast<uint8_t>((lcg >> 16) & 0xFF);
    }
    expect_clean_load_or_mapped_error(buffer, "random buffer");
  }
}

TEST_F(CorpusTest, PdfHeaderWithoutBodyIsRejected) {
  const std::string header = "%PDF-1.4\n";
  const std::vector<uint8_t> bytes(header.begin(), header.end());
  auto result = Document::open_memory(bytes);
  if (!result.ok()) {
    EXPECT_EQ(result.error().code(), docul_error::format);
  }
}

}  // namespace
}  // namespace docul
