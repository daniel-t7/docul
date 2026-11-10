# Phase 0: smoke binary — proves the pinned PDFium + CMake toolchain works.
# GoogleTest suites arrive with Phase 1; golden images with Phase 2.

add_executable(docul_smoke smoke/smoke_main.cpp)
target_link_libraries(docul_smoke PRIVATE pdfium)
docul_apply_warnings(docul_smoke)

function(docul_add_smoke_test name fixture expected)
  add_test(NAME ${name}
    COMMAND docul_smoke "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/${fixture}" ${expected})
endfunction()

docul_add_smoke_test(smoke_hello     hello.pdf     1)
docul_add_smoke_test(smoke_multipage multipage.pdf 10)
docul_add_smoke_test(smoke_empty     empty.pdf     -1) # -1: load must be rejected
docul_add_smoke_test(smoke_corrupt   corrupt.pdf   -1)

# ---------------------------------------------------------------------------
# Phase 1: GoogleTest unit suites.

include(FetchContent)
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.15.2
)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(docul_unit_tests
  unit/pdfium_global_test.cpp
  unit/error_test.cpp
  unit/document_test.cpp
  unit/page_test.cpp
  unit/page_cache_test.cpp
  unit/corpus_test.cpp
  unit/render_test.cpp
  unit/region_test.cpp
  unit/bitmap_lifetime_test.cpp
  unit/bitmap_cache_test.cpp
  unit/thumbnail_test.cpp
  unit/advanced_test.cpp
  unit/native_lifecycle_test.cpp
  unit/golden_test.cpp
)
target_link_libraries(docul_unit_tests PRIVATE docul::docul_core GTest::gtest_main)
target_include_directories(docul_unit_tests PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../src    # internal headers (pdfium_global_test)
  ${CMAKE_CURRENT_SOURCE_DIR}/support   # sha256 for golden tests
)
target_compile_definitions(docul_unit_tests PRIVATE
  DOCUL_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
  DOCUL_TEST_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
)
docul_apply_warnings(docul_unit_tests)

include(GoogleTest)
gtest_discover_tests(docul_unit_tests)

# ---------------------------------------------------------------------------
# Phase 2: rendering benchmark (not registered with CTest; run manually).
add_executable(docul_render_bench bench/render_bench.cpp)
target_link_libraries(docul_render_bench PRIVATE docul::docul_core)
target_compile_definitions(docul_render_bench PRIVATE
  DOCUL_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
)
docul_apply_warnings(docul_render_bench)

add_executable(docul_c_abi_test c_abi/c_abi_test.c)
target_link_libraries(docul_c_abi_test PRIVATE docul::docul_core)
target_include_directories(docul_c_abi_test PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../include
)
target_compile_definitions(docul_c_abi_test PRIVATE
  DOCUL_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
)
docul_apply_warnings(docul_c_abi_test)
add_test(NAME c_abi_conformance COMMAND docul_c_abi_test)

add_executable(docul_c_abi_advanced_test c_abi/c_abi_advanced_test.c)
target_link_libraries(docul_c_abi_advanced_test PRIVATE docul::docul_core)
target_include_directories(docul_c_abi_advanced_test PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../include
)
target_compile_definitions(docul_c_abi_advanced_test PRIVATE
  DOCUL_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
)
docul_apply_warnings(docul_c_abi_advanced_test)
add_test(NAME c_abi_advanced COMMAND docul_c_abi_advanced_test)
