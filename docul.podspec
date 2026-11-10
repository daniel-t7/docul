Pod::Spec.new do |s|
  s.name = 'Docul'
  s.version = '0.1.0'
  s.summary = 'High-performance PDF rendering for Expo'
  s.homepage = 'https://github.com/daniel-t7/docul'
  s.source = { :path => '.' }
  s.platforms = { :ios => '15.0' }
  s.swift_version = '5.9'
  s.source_files = 'ios/**/*.{swift,h,m,mm}'
  s.module_map = 'ios/DoculCore.modulemap'
  s.dependency 'ExpoModulesCore'
end
