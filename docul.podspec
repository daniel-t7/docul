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
  s.source_files = 'ios/*.{swift,h,m,mm}', 'cpp/src/*.cpp'
  s.preserve_paths = 'ios/pdfium/include/**/*.h', 'cpp/include/**/*.h',
                     'cpp/src/**/*.hpp', 'ios/DoculCore.modulemap'
  s.vendored_frameworks = 'ios/pdfium.xcframework'
  s.pod_target_xcconfig = {
    'DEFINES_MODULE' => 'YES',
    'HEADER_SEARCH_PATHS' => '$(inherited) "$(PODS_TARGET_SRCROOT)/ios/pdfium/include" "$(PODS_TARGET_SRCROOT)/cpp/include" "$(PODS_TARGET_SRCROOT)/cpp/src"',
    'CLANG_CXX_LANGUAGE_STANDARD' => 'c++20',
    'CLANG_CXX_LIBRARY' => 'libc++',
    # Expose the C ABI to this pod's Swift sources as the `DoculCore` module.
    # `s.module_map` must stay unset: CocoaPods has to generate the `Docul`
    # module that Expo autolinking imports (it copies custom module maps into
    # Target Support Files, which would break the relative header path).
    'OTHER_SWIFT_FLAGS' => '$(inherited) -Xcc -fmodule-map-file=$(PODS_TARGET_SRCROOT)/ios/DoculCore.modulemap'
  }
  s.dependency 'ExpoModulesCore'
end
