cmake_minimum_required(VERSION 3.22)
project(docul_jni LANGUAGES CXX)

# docul C++ core lives in the repository's cpp/ tree; the pinned prebuilt
# PDFium archives live in cpp/third_party/pdfium/android-<abi> (fetched by
# cpp/scripts/fetch-pdfium.sh --platform android).
set(DOCUL_CPP_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../cpp")

# Prefer the staged package layout (android/src/main/jniLibs + android/pdfium,
# produced by scripts/stage-android-pdfium.sh for npm consumers); fall back to
# the repository's cpp/third_party checkout for local development.
set(DOCUL_STAGED_SO "${CMAKE_CURRENT_LIST_DIR}/../jniLibs/${ANDROID_ABI}/libpdfium.so")
set(DOCUL_STAGED_INCLUDE "${CMAKE_CURRENT_LIST_DIR}/../../../pdfium/include")

if(EXISTS "${DOCUL_STAGED_SO}")
  set(DOCUL_PDFIUM_SO "${DOCUL_STAGED_SO}")
  set(DOCUL_PDFIUM_INCLUDE "${DOCUL_STAGED_INCLUDE}")
else()
  if(ANDROID_ABI STREQUAL "armeabi-v7a")
    set(DOCUL_PDFIUM_ABI "android-arm")
  elseif(ANDROID_ABI STREQUAL "arm64-v8a")
    set(DOCUL_PDFIUM_ABI "android-arm64")
  elseif(ANDROID_ABI STREQUAL "x86")
    set(DOCUL_PDFIUM_ABI "android-x86")
  elseif(ANDROID_ABI STREQUAL "x86_64")
    set(DOCUL_PDFIUM_ABI "android-x64")
  else()
    message(FATAL_ERROR "docul: unsupported ANDROID_ABI '${ANDROID_ABI}'")
  endif()

  set(DOCUL_PDFIUM_DIR "${DOCUL_CPP_ROOT}/third_party/pdfium/${DOCUL_PDFIUM_ABI}")
  if(NOT EXISTS "${DOCUL_PDFIUM_DIR}/lib/libpdfium.so")
    message(FATAL_ERROR
      "docul: PDFium binaries missing at ${DOCUL_PDFIUM_DIR}.\n"
      "Run: ${DOCUL_CPP_ROOT}/scripts/fetch-pdfium.sh --platform android")
  endif()
  set(DOCUL_PDFIUM_SO "${DOCUL_PDFIUM_DIR}/lib/libpdfium.so")
  set(DOCUL_PDFIUM_INCLUDE "${DOCUL_PDFIUM_DIR}/include")
endif()

add_library(pdfium SHARED IMPORTED)
set_target_properties(pdfium PROPERTIES
  IMPORTED_LOCATION "${DOCUL_PDFIUM_SO}"
  INTERFACE_INCLUDE_DIRECTORIES "${DOCUL_PDFIUM_INCLUDE}")

add_library(docul_core STATIC
  ${DOCUL_CPP_ROOT}/src/error.cpp
  ${DOCUL_CPP_ROOT}/src/pdfium_global.cpp
  ${DOCUL_CPP_ROOT}/src/document.cpp
  ${DOCUL_CPP_ROOT}/src/page.cpp
  ${DOCUL_CPP_ROOT}/src/page_cache.cpp
  ${DOCUL_CPP_ROOT}/src/bitmap_payload.cpp
  ${DOCUL_CPP_ROOT}/src/bitmap_cache.cpp
  ${DOCUL_CPP_ROOT}/src/renderer.cpp
  ${DOCUL_CPP_ROOT}/src/thumbnail.cpp
  ${DOCUL_CPP_ROOT}/src/advanced.cpp
  ${DOCUL_CPP_ROOT}/src/c_abi.cpp
)
target_include_directories(docul_core PUBLIC
  "${DOCUL_CPP_ROOT}/include"
  PRIVATE "${DOCUL_CPP_ROOT}/src")
target_link_libraries(docul_core PUBLIC pdfium)
target_compile_features(docul_core PUBLIC cxx_std_20)

add_library(docul_jni SHARED docul_jni.cpp)
target_include_directories(docul_jni PRIVATE
  "${DOCUL_CPP_ROOT}/include")
target_compile_features(docul_jni PRIVATE cxx_std_20)
target_link_libraries(docul_jni docul_core log)
