cmake_minimum_required(VERSION 3.24)

project(docul
  VERSION 0.1.0
  DESCRIPTION "docul — high-performance mobile PDF engine (C++ core)"
  LANGUAGES C CXX)

option(DOCUL_BUILD_TESTS "Build docul tests" ON)
option(DOCUL_WERROR "Treat compiler warnings as errors" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)

# Locate the pinned, prebuilt PDFium (see third_party/pdfium.version and
# scripts/fetch-pdfium.sh). Exposes the imported target `pdfium`.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
find_package(PDFium REQUIRED)

# Shared warning profile for all docul targets (Phase 1+ applies it to the
# core library as well).
function(docul_apply_warnings target)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  else()
    target_compile_options(${target} PRIVATE /W4)
  endif()
  if(DOCUL_WERROR)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
      target_compile_options(${target} PRIVATE -Werror)
    else()
      target_compile_options(${target} PRIVATE /WX)
    endif()
  endif()
endfunction()

if(DOCUL_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
