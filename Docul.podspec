require 'json'

package = JSON.parse(File.read(File.join(__dir__, 'package.json')))

Pod::Spec.new do |s|
  s.name = 'Docul'
  s.version = package['version']
  s.summary = package['description']
  s.description = package['description']
  s.license = { :type => package['license'] || 'MIT', :file => 'LICENSE' }
  s.author = package['author'] || 'daniel-t7'
  s.homepage = 'https://github.com/daniel-t7/docul'
  s.source = { :git => 'https://github.com/daniel-t7/docul.git', :tag => "v#{s.version}" }
  s.platforms = { :ios => '16.4' }
  s.swift_version = '5.9'
  s.static_framework = true
  # Only the pod's own sources. PDFium headers under ios/pdfium/include are
  # consumed through HEADER_SEARCH_PATHS; compiling them as pod sources would
  # duplicate declarations and break the generated umbrella header.
  s.source_files = 'ios/*.{swift,h,m,mm}', 'cpp/src/*.cpp',
                   'cpp/include/docul/docul.h', 'cpp/include/docul/docul_types.h'
  s.preserve_paths = 'ios/pdfium/include/**/*.h', 'cpp/include/**/*.h',
                     'cpp/src/**/*.hpp', 'ios/DoculCore.modulemap'
  s.vendored_frameworks = 'ios/pdfium.xcframework'
  s.pod_target_xcconfig = {
    'DEFINES_MODULE' => 'YES',
    'HEADER_SEARCH_PATHS' => '$(inherited) "$(PODS_TARGET_SRCROOT)/ios/pdfium/include" "$(PODS_TARGET_SRCROOT)/cpp/include" "$(PODS_TARGET_SRCROOT)/cpp/src"',
    'CLANG_CXX_LANGUAGE_STANDARD' => 'c++20',
    'CLANG_CXX_LIBRARY' => 'libc++',
    # The C ABI is a public pod header (see `s.source_files`), so both this
    # pod's Swift sources and the app target that compiles
    # `ExpoModulesProvider.swift` can see the `docul_*` functions without a
    # custom module map. Setting `s.module_map` would replace CocoaPods'
    # generated `Docul` module that Expo autolinking imports.
  }
  s.dependency 'ExpoModulesCore'
end
