# FindPDFium.cmake — locate the docul-pinned prebuilt PDFium distribution.
#
# Inputs (optional):
#   DOCUL_PDFIUM_DIR — explicit path to an extracted PDFium archive
#                      (e.g. third_party/pdfium/mac-arm64). Used as-is when set.
#
# Auto-detection when DOCUL_PDFIUM_DIR is not set:
#   1. third_party/pdfium/host   (manual override directory)
#   2. third_party/pdfium/mac-arm64 or mac-x64 (macOS host, by processor)
#
# Result: the `pdfium` imported target defined by the archive's own
# PDFiumConfig.cmake, plus PDFium_FOUND / PDFium_VERSION.
#
# The archives are fetched by scripts/fetch-pdfium.sh from the pinned
# bblanchon/pdfium-binaries release (see third_party/pdfium.version).

set(_docul_pdfium_root "${CMAKE_CURRENT_LIST_DIR}/../third_party/pdfium")

if(NOT DEFINED DOCUL_PDFIUM_DIR OR DOCUL_PDFIUM_DIR STREQUAL "")
  if(EXISTS "${_docul_pdfium_root}/host/PDFiumConfig.cmake")
    set(DOCUL_PDFIUM_DIR "${_docul_pdfium_root}/host")
  elseif(APPLE)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
      set(DOCUL_PDFIUM_DIR "${_docul_pdfium_root}/mac-arm64")
    else()
      set(DOCUL_PDFIUM_DIR "${_docul_pdfium_root}/mac-x64")
    endif()
  endif()
endif()

if(NOT DEFINED DOCUL_PDFIUM_DIR OR DOCUL_PDFIUM_DIR STREQUAL "")
  message(FATAL_ERROR
    "PDFium distribution not found — no host candidate available.\n"
    "Fetch the pinned binaries first:\n"
    "  cpp/scripts/fetch-pdfium.sh --platform host\n"
    "or point DOCUL_PDFIUM_DIR at an extracted archive.")
endif()

if(NOT EXISTS "${DOCUL_PDFIUM_DIR}/PDFiumConfig.cmake")
  message(FATAL_ERROR
    "PDFium distribution incomplete at '${DOCUL_PDFIUM_DIR}':\n"
    "PDFiumConfig.cmake is missing.\n"
    "Fetch the pinned binaries:\n"
    "  cpp/scripts/fetch-pdfium.sh --platform host --force")
endif()

find_package(PDFium REQUIRED NO_DEFAULT_PATH PATHS "${DOCUL_PDFIUM_DIR}")
