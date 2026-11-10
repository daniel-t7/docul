#include "docul/error.hpp"

#include <string>

namespace docul {

Error map_pdfium_error(unsigned long pdfium_error_code, const std::string& context) {
  docul_error code;
  switch (pdfium_error_code) {
    case 1: code = docul_error::unknown; break;
    case 2: code = docul_error::file; break;
    case 3: code = docul_error::format; break;
    case 4: code = docul_error::password; break;
    case 5: code = docul_error::security; break;
    case 6: code = docul_error::page; break;
    default: code = docul_error::unknown; break;
  }
  const char* reason;
  switch (code) {
    case docul_error::file: reason = "file not found or could not be opened"; break;
    case docul_error::format: reason = "not a PDF or corrupted PDF"; break;
    case docul_error::password: reason = "password required or incorrect password"; break;
    case docul_error::security: reason = "unsupported security scheme"; break;
    case docul_error::page: reason = "page not found or content error"; break;
    default: reason = "unknown PDFium error"; break;
  }
  return Error(code, context + ": " + reason + " (FPDF_GetLastError=" +
                      std::to_string(pdfium_error_code) + ")");
}

}  // namespace docul
