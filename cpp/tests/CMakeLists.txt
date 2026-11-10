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
docul_add_smoke_test(smoke_corrupt   corrupt.pdf   -1) # -1: load must be rejected
