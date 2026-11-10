Pod::Spec.new do |s|
  s.name = 'Docul'
  s.version = '0.1.0'
  s.summary = 'High-performance PDF rendering for Expo'
  s.homepage = 'https://github.com/daniel-t7/docul'
  s.source = { :path => '.' }
  s.platforms = { :ios => '17.0' }
  s.swift_version = '5.9'
  s.source_files = 'ios/**/*.{swift,h,m,mm}', '../cpp/src/*.cpp'
  s.preserve_paths = 'ios/pdfium/include/**/*.h', 'cpp/include/**/*.h', 'cpp/src/**/*.hpp'
  s.vendored_frameworks = 'ios/pdfium.xcframework'
  s.xcconfig = {
    'HEADER_SEARCH_PATHS' => '"$(PODS_TARGET_SRCROOT)/ios/pdfium/include" "$(PODS_TARGET_SRCROOT)/cpp/include" "$(PODS_TARGET_SRCROOT)/cpp/src" "$(PODS_TARGET_SRCROOT)/cpp/third_party/pdfium/ios-device-arm64/include"',
    'CLANG_CXX_LANGUAGE_STANDARD' => 'c++20',
    'CLANG_CXX_LIBRARY' => 'libc++'
  }
  s.module_map = 'ios/DoculCore.modulemap'
  s.dependency 'ExpoModulesCore'
end
