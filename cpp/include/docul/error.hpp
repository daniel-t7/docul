// error.hpp — docul error model shared by the whole C++ core.
//
// Two layers (implementation-plan §4.8):
//   * `docul_error` — stable numeric codes. The 1..6 block maps 1:1 to
//     PDFium's FPDF_ERR_* codes; docul-specific codes start at 100 and are
//     part of the future C ABI contract, so never renumber them.
//   * `Error`       — code + human-readable message (C++ layer convenience).
//   * `Result<T>`   — value-or-error return type used across the core API.
//     Supports move-only payloads (Document, Page, ...).
#ifndef DOCUL_ERROR_HPP_
#define DOCUL_ERROR_HPP_

#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace docul {

enum class docul_error : int32_t {
  ok = 0,
  // pdfium-mapped (values must stay identical to FPDF_ERR_*)
  unknown = 1,   // FPDF_ERR_UNKNOWN
  file = 2,      // FPDF_ERR_FILE
  format = 3,    // FPDF_ERR_FORMAT
  password = 4,  // FPDF_ERR_PASSWORD
  security = 5,  // FPDF_ERR_SECURITY
  page = 6,      // FPDF_ERR_PAGE
  // docul-specific (stable, never renumber)
  library_not_initialized = 100,
  invalid_handle = 101,
  invalid_argument = 102,
  out_of_memory = 103,
  page_out_of_range = 104,
  render_aborted = 105,
  too_many_views = 106,
};

class Error {
 public:
  Error(docul_error code, std::string message)
      : code_(code), message_(std::move(message)) {}

  docul_error code() const { return code_; }
  const std::string& message() const { return message_; }

 private:
  docul_error code_;
  std::string message_;
};

// Maps a raw FPDF_GetLastError() value to a docul error code. Pure function:
// it does NOT call PDFium itself — the caller must have read the value while
// still holding the PDFium lock (see implementation-plan §1.3 / §4.2).
Error map_pdfium_error(unsigned long pdfium_error_code, const std::string& context);

template <typename T>
class [[nodiscard]] Result {
 public:
  Result(T value) : storage_(std::in_place_index<0>, std::move(value)) {}
  Result(Error error) : storage_(std::in_place_index<1>, std::move(error)) {}

  static Result success(T value) { return Result(std::move(value)); }
  static Result failure(Error error) { return Result(std::move(error)); }
  template <typename... Args>
  static Result failure(docul_error code, Args&&... message_parts) {
    return Result(Error(code, std::string(std::forward<Args>(message_parts)...)));
  }

  bool ok() const { return storage_.index() == 0; }
  explicit operator bool() const { return ok(); }

  // Access the payload. Valid only when ok().
  T& value() & { return std::get<0>(storage_); }
  const T& value() const & { return std::get<0>(storage_); }
  T&& value() && { return std::get<0>(std::move(storage_)); }

  // Move the payload out. Valid only when ok().
  T take() { return std::get<0>(std::move(storage_)); }

  // Access the error. Valid only when !ok().
  const Error& error() const { return std::get<1>(storage_); }

 private:
  std::variant<T, Error> storage_;
};

template <>
class [[nodiscard]] Result<void> {
 public:
  /*implicit*/ Result() : error_(std::nullopt) {}
  /*implicit*/ Result(Error error) : error_(std::move(error)) {}

  static Result success() { return Result(); }
  static Result failure(Error error) { return Result(std::move(error)); }
  template <typename... Args>
  static Result failure(docul_error code, Args&&... message_parts) {
    return Result(Error(code, std::string(std::forward<Args>(message_parts)...)));
  }

  bool ok() const { return !error_.has_value(); }
  explicit operator bool() const { return ok(); }
  const Error& error() const { return *error_; }

 private:
  std::optional<Error> error_;
};

}  // namespace docul

#endif  // DOCUL_ERROR_HPP_
