// pdfium_global_test.cpp — library lifecycle and refcount semantics.
#include <gtest/gtest.h>

#include "pdfium_global.hpp"

namespace docul {
namespace {

TEST(PdfiumGlobalTest, RefcountInitializesAndDestroys) {
  PdfiumGlobal& g = PdfiumGlobal::instance();
  PdfiumLock lock(g.mutex());

  const int before = g.ref_count();
  g.retain_locked();
  EXPECT_TRUE(g.initialized());
  EXPECT_EQ(g.ref_count(), before + 1);

  g.release_locked();
  // When the last reference drops the library is destroyed — but documents
  // hold references, so a test that opened one (e.g. document_test) may
  // still keep refs alive. Only assert the balance, not global zero.
  EXPECT_EQ(g.ref_count(), before);
}

TEST(PdfiumGlobalTest, NestedLockingIsSafe) {
  // The mutex is recursive by design (implementation-plan §4.1): locked
  // methods must compose without self-deadlock.
  PdfiumGlobal& g = PdfiumGlobal::instance();
  PdfiumLock outer(g.mutex());
  {
    PdfiumLock inner(g.mutex());  // must not deadlock
    SUCCEED();
  }
  SUCCEED();
}

TEST(PdfiumGlobalTest, UnbalancedReleaseIsIgnored) {
  PdfiumGlobal& g = PdfiumGlobal::instance();
  PdfiumLock lock(g.mutex());
  const int before = g.ref_count();
  g.release_locked();  // defensive: must not underflow
  EXPECT_GE(g.ref_count(), 0);
  // Restore the balance for other tests.
  while (g.ref_count() < before) {
    g.retain_locked();
  }
  EXPECT_EQ(g.ref_count(), before);
}

}  // namespace
}  // namespace docul
