include(cmake/LibFuzzer.cmake)
include(CMakeDependentOption)
include(CheckCXXCompilerFlag)

include(CheckCXXSourceCompiles)

macro(DacoViewer_supports_sanitizers)
  # Emscripten doesn't support sanitizers
  if(EMSCRIPTEN)
    set(SUPPORTS_UBSAN OFF)
    set(SUPPORTS_ASAN OFF)
  elseif((CMAKE_CXX_COMPILER_ID MATCHES ".*Clang.*" OR CMAKE_CXX_COMPILER_ID MATCHES ".*GNU.*") AND NOT WIN32)

    message(STATUS "Sanity checking UndefinedBehaviorSanitizer, it should be supported on this platform")
    set(TEST_PROGRAM "int main() { return 0; }")

    # Check if UndefinedBehaviorSanitizer works at link time
    set(CMAKE_REQUIRED_FLAGS "-fsanitize=undefined")
    set(CMAKE_REQUIRED_LINK_OPTIONS "-fsanitize=undefined")
    check_cxx_source_compiles("${TEST_PROGRAM}" HAS_UBSAN_LINK_SUPPORT)

    if(HAS_UBSAN_LINK_SUPPORT)
      message(STATUS "UndefinedBehaviorSanitizer is supported at both compile and link time.")
      set(SUPPORTS_UBSAN ON)
    else()
      message(WARNING "UndefinedBehaviorSanitizer is NOT supported at link time.")
      set(SUPPORTS_UBSAN OFF)
    endif()
  else()
    set(SUPPORTS_UBSAN OFF)
  endif()

  if((CMAKE_CXX_COMPILER_ID MATCHES ".*Clang.*" OR CMAKE_CXX_COMPILER_ID MATCHES ".*GNU.*") AND WIN32)
    set(SUPPORTS_ASAN OFF)
  else()
    if(NOT WIN32)
      message(STATUS "Sanity checking AddressSanitizer, it should be supported on this platform")
      set(TEST_PROGRAM "int main() { return 0; }")

      # Check if AddressSanitizer works at link time
      set(CMAKE_REQUIRED_FLAGS "-fsanitize=address")
      set(CMAKE_REQUIRED_LINK_OPTIONS "-fsanitize=address")
      check_cxx_source_compiles("${TEST_PROGRAM}" HAS_ASAN_LINK_SUPPORT)

      if(HAS_ASAN_LINK_SUPPORT)
        message(STATUS "AddressSanitizer is supported at both compile and link time.")
        set(SUPPORTS_ASAN ON)
      else()
        message(WARNING "AddressSanitizer is NOT supported at link time.")
        set(SUPPORTS_ASAN OFF)
      endif()
    else()
      set(SUPPORTS_ASAN ON)
    endif()
  endif()
endmacro()

macro(DacoViewer_setup_options)
  option(DacoViewer_ENABLE_HARDENING "Enable hardening" ON)
  option(DacoViewer_ENABLE_COVERAGE "Enable coverage reporting" OFF)
  cmake_dependent_option(
    DacoViewer_ENABLE_GLOBAL_HARDENING
    "Attempt to push hardening options to built dependencies"
    ON
    DacoViewer_ENABLE_HARDENING
    OFF)

  DacoViewer_supports_sanitizers()

  if(NOT PROJECT_IS_TOP_LEVEL OR DacoViewer_PACKAGING_MAINTAINER_MODE)
    option(DacoViewer_ENABLE_IPO "Enable IPO/LTO" OFF)
    option(DacoViewer_WARNINGS_AS_ERRORS "Treat Warnings As Errors" OFF)
    option(DacoViewer_ENABLE_SANITIZER_ADDRESS "Enable address sanitizer" OFF)
    option(DacoViewer_ENABLE_SANITIZER_LEAK "Enable leak sanitizer" OFF)
    option(DacoViewer_ENABLE_SANITIZER_UNDEFINED "Enable undefined sanitizer" OFF)
    option(DacoViewer_ENABLE_SANITIZER_THREAD "Enable thread sanitizer" OFF)
    option(DacoViewer_ENABLE_SANITIZER_MEMORY "Enable memory sanitizer" OFF)
    option(DacoViewer_ENABLE_UNITY_BUILD "Enable unity builds" OFF)
    option(DacoViewer_ENABLE_CLANG_TIDY "Enable clang-tidy" OFF)
    option(DacoViewer_ENABLE_CPPCHECK "Enable cpp-check analysis" OFF)
    option(DacoViewer_ENABLE_PCH "Enable precompiled headers" OFF)
    option(DacoViewer_ENABLE_CACHE "Enable ccache" OFF)
  else()
    option(DacoViewer_ENABLE_IPO "Enable IPO/LTO" ON)
    option(DacoViewer_WARNINGS_AS_ERRORS "Treat Warnings As Errors" ON)
    option(DacoViewer_ENABLE_SANITIZER_ADDRESS "Enable address sanitizer" ${SUPPORTS_ASAN})
    option(DacoViewer_ENABLE_SANITIZER_LEAK "Enable leak sanitizer" OFF)
    option(DacoViewer_ENABLE_SANITIZER_UNDEFINED "Enable undefined sanitizer" ${SUPPORTS_UBSAN})
    option(DacoViewer_ENABLE_SANITIZER_THREAD "Enable thread sanitizer" OFF)
    option(DacoViewer_ENABLE_SANITIZER_MEMORY "Enable memory sanitizer" OFF)
    option(DacoViewer_ENABLE_UNITY_BUILD "Enable unity builds" OFF)
    option(DacoViewer_ENABLE_CLANG_TIDY "Enable clang-tidy" ON)
    option(DacoViewer_ENABLE_CPPCHECK "Enable cpp-check analysis" ON)
    option(DacoViewer_ENABLE_PCH "Enable precompiled headers" OFF)
    option(DacoViewer_ENABLE_CACHE "Enable ccache" ON)
  endif()

  if(NOT PROJECT_IS_TOP_LEVEL)
    mark_as_advanced(
      DacoViewer_ENABLE_IPO
      DacoViewer_WARNINGS_AS_ERRORS
      DacoViewer_ENABLE_SANITIZER_ADDRESS
      DacoViewer_ENABLE_SANITIZER_LEAK
      DacoViewer_ENABLE_SANITIZER_UNDEFINED
      DacoViewer_ENABLE_SANITIZER_THREAD
      DacoViewer_ENABLE_SANITIZER_MEMORY
      DacoViewer_ENABLE_UNITY_BUILD
      DacoViewer_ENABLE_CLANG_TIDY
      DacoViewer_ENABLE_CPPCHECK
      DacoViewer_ENABLE_COVERAGE
      DacoViewer_ENABLE_PCH
      DacoViewer_ENABLE_CACHE)
  endif()

  DacoViewer_check_libfuzzer_support(LIBFUZZER_SUPPORTED)
  if(LIBFUZZER_SUPPORTED
     AND (DacoViewer_ENABLE_SANITIZER_ADDRESS
          OR DacoViewer_ENABLE_SANITIZER_THREAD
          OR DacoViewer_ENABLE_SANITIZER_UNDEFINED))
    set(DEFAULT_FUZZER ON)
  else()
    set(DEFAULT_FUZZER OFF)
  endif()

  option(DacoViewer_BUILD_FUZZ_TESTS "Enable fuzz testing executable" ${DEFAULT_FUZZER})

endmacro()

macro(DacoViewer_global_options)
  if(DacoViewer_ENABLE_IPO)
    include(cmake/InterproceduralOptimization.cmake)
    DacoViewer_enable_ipo()
  endif()

  DacoViewer_supports_sanitizers()

  if(DacoViewer_ENABLE_HARDENING AND DacoViewer_ENABLE_GLOBAL_HARDENING)
    include(cmake/Hardening.cmake)
    if(NOT SUPPORTS_UBSAN
       OR DacoViewer_ENABLE_SANITIZER_UNDEFINED
       OR DacoViewer_ENABLE_SANITIZER_ADDRESS
       OR DacoViewer_ENABLE_SANITIZER_THREAD
       OR DacoViewer_ENABLE_SANITIZER_LEAK)
      set(ENABLE_UBSAN_MINIMAL_RUNTIME FALSE)
    else()
      set(ENABLE_UBSAN_MINIMAL_RUNTIME TRUE)
    endif()
    message("${DacoViewer_ENABLE_HARDENING} ${ENABLE_UBSAN_MINIMAL_RUNTIME} ${DacoViewer_ENABLE_SANITIZER_UNDEFINED}")
    DacoViewer_enable_hardening(DacoViewer_options ON ${ENABLE_UBSAN_MINIMAL_RUNTIME})
  endif()
endmacro()

macro(DacoViewer_local_options)
  if(PROJECT_IS_TOP_LEVEL)
    include(cmake/StandardProjectSettings.cmake)
  endif()

  add_library(DacoViewer_warnings INTERFACE)
  add_library(DacoViewer_options INTERFACE)

  include(cmake/CompilerWarnings.cmake)
  DacoViewer_set_project_warnings(
    DacoViewer_warnings
    ${DacoViewer_WARNINGS_AS_ERRORS}
    ""
    ""
    ""
    "")

  include(cmake/Linker.cmake)
  # Must configure each target with linker options, we're avoiding setting it globally for now

  if(NOT EMSCRIPTEN)
    include(cmake/Sanitizers.cmake)
    DacoViewer_enable_sanitizers(
      DacoViewer_options
      ${DacoViewer_ENABLE_SANITIZER_ADDRESS}
      ${DacoViewer_ENABLE_SANITIZER_LEAK}
      ${DacoViewer_ENABLE_SANITIZER_UNDEFINED}
      ${DacoViewer_ENABLE_SANITIZER_THREAD}
      ${DacoViewer_ENABLE_SANITIZER_MEMORY})
  endif()

  set_target_properties(DacoViewer_options PROPERTIES UNITY_BUILD ${DacoViewer_ENABLE_UNITY_BUILD})

  if(DacoViewer_ENABLE_PCH)
    target_precompile_headers(
      DacoViewer_options
      INTERFACE
      <vector>
      <string>
      <utility>)
  endif()

  if(DacoViewer_ENABLE_CACHE)
    include(cmake/Cache.cmake)
    DacoViewer_enable_cache()
  endif()

  include(cmake/StaticAnalyzers.cmake)
  if(DacoViewer_ENABLE_CLANG_TIDY)
    DacoViewer_enable_clang_tidy(DacoViewer_options ${DacoViewer_WARNINGS_AS_ERRORS})
  endif()

  if(DacoViewer_ENABLE_CPPCHECK)
    DacoViewer_enable_cppcheck(${DacoViewer_WARNINGS_AS_ERRORS} "" # override cppcheck options
    )
  endif()

  if(DacoViewer_ENABLE_COVERAGE)
    include(cmake/Tests.cmake)
    DacoViewer_enable_coverage(DacoViewer_options)
  endif()

  if(DacoViewer_WARNINGS_AS_ERRORS)
    check_cxx_compiler_flag("-Wl,--fatal-warnings" LINKER_FATAL_WARNINGS)
    if(LINKER_FATAL_WARNINGS)
      # This is not working consistently, so disabling for now
      # target_link_options(DacoViewer_options INTERFACE -Wl,--fatal-warnings)
    endif()
  endif()

  if(DacoViewer_ENABLE_HARDENING AND NOT DacoViewer_ENABLE_GLOBAL_HARDENING)
    include(cmake/Hardening.cmake)
    if(NOT SUPPORTS_UBSAN
       OR DacoViewer_ENABLE_SANITIZER_UNDEFINED
       OR DacoViewer_ENABLE_SANITIZER_ADDRESS
       OR DacoViewer_ENABLE_SANITIZER_THREAD
       OR DacoViewer_ENABLE_SANITIZER_LEAK)
      set(ENABLE_UBSAN_MINIMAL_RUNTIME FALSE)
    else()
      set(ENABLE_UBSAN_MINIMAL_RUNTIME TRUE)
    endif()
    DacoViewer_enable_hardening(DacoViewer_options OFF ${ENABLE_UBSAN_MINIMAL_RUNTIME})
  endif()

endmacro()
