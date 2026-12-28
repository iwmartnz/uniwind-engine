require "json"

package = JSON.parse(File.read(File.join(__dir__, "package.json")))

Pod::Spec.new do |s|
  s.name         = "UniwindEngine"
  s.version      = package["version"]
  s.summary      = package["description"]
  s.homepage     = "https://internal.local/uniwind-engine"
  s.license      = "UNLICENSED"
  s.authors      = "Internal Engineering"

  s.platforms    = { :ios => "15.1", :tvos => "15.1" }
  s.source       = { :path => "." }

  s.source_files = [
    "cpp/core/**/*.{h,hpp,cpp}",
    "cpp/shadow/**/*.{h,hpp,cpp}",
    "cpp/diagnostics/**/*.{h,hpp,cpp}",
    "cpp/bridge/**/*.{h,hpp,cpp}",
    "ios/**/*.{h,hpp,m,mm,swift}"
  ]

  s.private_header_files = [
    "cpp/**/*.hpp",
    "cpp/**/*.h"
  ]

  s.exclude_files = [
    "cpp/tests/**/*"
  ]

  # Precompiled Header (PCH) for faster clean & incremental iOS builds
  s.prefix_header_file = "ios/UniwindEngine-Prefix.pch"

  s.pod_target_xcconfig = {
    "CLANG_CXX_LANGUAGE_STANDARD" => "c++20",
    "GCC_PRECOMPILE_PREFIX_HEADER" => "YES",
    "GCC_PREFIX_HEADER" => "$(PODS_TARGET_SRCROOT)/ios/UniwindEngine-Prefix.pch",
    "GCC_PREPROCESSOR_DEFINITIONS" => "$(inherited) UNIWIND_PLATFORM_IOS=1 UNIWIND_DIAGNOSTICS=1",
    "OTHER_CPLUSPLUSFLAGS" => "$(inherited) -DFOLLY_NO_CONFIG -DFOLLY_MOBILE=1 -DFOLLY_USE_LIBCPP=1 -O3",
    "HEADER_SEARCH_PATHS" => [
      "\"$(PODS_TARGET_SRCROOT)/cpp\"",
      "\"$(PODS_TARGET_SRCROOT)/cpp/pch\""
    ].join(" "),
    "SWIFT_VERSION" => "5.9",
    "DEFINES_MODULE" => "YES"
  }

  s.dependency "React-Core"
  s.dependency "React-jsi"
end
