cmake_minimum_required(VERSION 3.22)
project(docul_jni LANGUAGES CXX)

add_library(docul_jni SHARED docul_jni.cpp)
target_include_directories(docul_jni PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}/../../../../cpp/include")
target_compile_features(docul_jni PRIVATE cxx_std_20)
target_link_libraries(docul_jni log)
