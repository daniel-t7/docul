// pdfium_global.hpp — PDFium process lifecycle + the global serialization lock.
//
// PDFium is single-threaded (implementation-plan §1.3): every FPDF_* call must
// be serialized. This singleton owns:
//   * a global recursive_mutex — the only gate to every PDFium call;
//     recursive, so a locked method may call another locked method (and,
//     from Phase 2/3 on, deferred bitmap destruction can run nested inside
//     a render critical section, §4.7).
//   * a reference count for the library itself: the 0→1 transition calls
//     FPDF_InitLibraryWithConfig, the 1→0 transition calls
//     FPDF_DestroyLibrary. Destroying while documents are open is therefore
//     impossible by construction — Document retains/releases the global.
#ifndef DOCUL_SRC_PDFIUM_GLOBAL_HPP_
#define DOCUL_SRC_PDFIUM_GLOBAL_HPP_

#include <cstdint>
#include <mutex>

namespace docul {

class PdfiumGlobal {
 public:
  static PdfiumGlobal& instance();

  PdfiumGlobal(const PdfiumGlobal&) = delete;
  PdfiumGlobal& operator=(const PdfiumGlobal&) = delete;

  using Mutex = std::recursive_mutex;

  // The global PDFium serialization lock. Guard every PDFium call with
  // std::lock_guard on this (recursive — nesting on the same thread is safe).
  Mutex& mutex() { return mutex_; }

  // Library lifetime management. Must be called with the mutex held.
  void retain_locked();
  void release_locked();

  bool initialized() const { return refs_ > 0; }
  int ref_count() const { return refs_; }

 private:
  PdfiumGlobal() = default;

  Mutex mutex_;  // guards refs_ AND every PDFium call in the process
  int refs_ = 0;
};

// RAII guard — the one visible place where the PDFium lock is taken.
struct PdfiumLock {
  explicit PdfiumLock(PdfiumGlobal::Mutex& m) : guard_(m) {}
  PdfiumLock(const PdfiumLock&) = delete;
  PdfiumLock& operator=(const PdfiumLock&) = delete;

 private:
  std::lock_guard<PdfiumGlobal::Mutex> guard_;
};

}  // namespace docul

#endif  // DOCUL_SRC_PDFIUM_GLOBAL_HPP_
