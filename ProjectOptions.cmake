include(cmake/LibFuzzer.cmake)
include(CMakeDependentOption)
include(CheckCXXCompilerFlag)

include(CheckCXXSourceCompiles)

macro(DACOVIEWER_supports_sanitizers)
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

macro(DACOVIEWER_setup_options)
  option(DACOVIEWER_ENABLE_HARDENING "Enable hardening" ON)
  option(DACOVIEWER_ENABLE_COVERAGE "Enable coverage reporting" OFF)
  cmake_dependent_option(
    DACOVIEWER_ENABLE_GLOBAL_HARDENING
    "Attempt to push hardening options to built dependencies"
    ON
    DACOVIEWER_ENABLE_HARDENING
    OFF)

  DACOVIEWER_supports_sanitizers()

  option(DACOVIEWER_ENABLE_IPO "Enable IPO/LTO" OFF)
  option(DACOVIEWER_WARNINGS_AS_ERRORS "Treat Warnings As Errors" OFF)
  option(DACOVIEWER_ENABLE_SANITIZER_ADDRESS "Enable address sanitizer" OFF)
  option(DACOVIEWER_ENABLE_SANITIZER_LEAK "Enable leak sanitizer" OFF)
  option(DACOVIEWER_ENABLE_SANITIZER_UNDEFINED "Enable undefined sanitizer" OFF)
  option(DACOVIEWER_ENABLE_SANITIZER_THREAD "Enable thread sanitizer" OFF)
  option(DACOVIEWER_ENABLE_SANITIZER_MEMORY "Enable memory sanitizer" OFF)
  option(DACOVIEWER_ENABLE_UNITY_BUILD "Enable unity builds" OFF)
  option(DACOVIEWER_ENABLE_CLANG_TIDY "Enable clang-tidy" OFF)
  option(DACOVIEWER_ENABLE_CPPCHECK "Enable cpp-check analysis" OFF)
  option(DACOVIEWER_ENABLE_PCH "Enable precompiled headers" OFF)
  option(DACOVIEWER_ENABLE_CACHE "Enable ccache" OFF)

endmacro()

macro(DACOVIEWER_global_options)
  if(DACOVIEWER_ENABLE_IPO)
    include(cmake/InterproceduralOptimization.cmake)
    DACOVIEWER_enable_ipo()
  endif()

  DACOVIEWER_supports_sanitizers()

  if(DACOVIEWER_ENABLE_HARDENING AND DACOVIEWER_ENABLE_GLOBAL_HARDENING)
    include(cmake/Hardening.cmake)
    if(NOT SUPPORTS_UBSAN
       OR DACOVIEWER_ENABLE_SANITIZER_UNDEFINED
       OR DACOVIEWER_ENABLE_SANITIZER_ADDRESS
       OR DACOVIEWER_ENABLE_SANITIZER_THREAD
       OR DACOVIEWER_ENABLE_SANITIZER_LEAK)
      set(ENABLE_UBSAN_MINIMAL_RUNTIME FALSE)
    else()
      set(ENABLE_UBSAN_MINIMAL_RUNTIME TRUE)
    endif()
    message("${DACOVIEWER_ENABLE_HARDENING} ${ENABLE_UBSAN_MINIMAL_RUNTIME} ${DACOVIEWER_ENABLE_SANITIZER_UNDEFINED}")
    DACOVIEWER_enable_hardening(DACOVIEWER_options ON ${ENABLE_UBSAN_MINIMAL_RUNTIME})
  endif()
endmacro()

macro(DACOVIEWER_local_options)
  if(PROJECT_IS_TOP_LEVEL)
    include(cmake/StandardProjectSettings.cmake)
  endif()

  add_library(DACOVIEWER_warnings INTERFACE)
  add_library(DACOVIEWER_options INTERFACE)

  include(cmake/CompilerWarnings.cmake)
  DACOVIEWER_set_project_warnings(
    DACOVIEWER_warnings
    ${DACOVIEWER_WARNINGS_AS_ERRORS}
    ""
    ""
    ""
    "")

  include(cmake/Linker.cmake)
  # Must configure each target with linker options, we're avoiding setting it globally for now

  if(NOT EMSCRIPTEN)
    include(cmake/Sanitizers.cmake)
    DACOVIEWER_enable_sanitizers(
      DACOVIEWER_options
      ${DACOVIEWER_ENABLE_SANITIZER_ADDRESS}
      ${DACOVIEWER_ENABLE_SANITIZER_LEAK}
      ${DACOVIEWER_ENABLE_SANITIZER_UNDEFINED}
      ${DACOVIEWER_ENABLE_SANITIZER_THREAD}
      ${DACOVIEWER_ENABLE_SANITIZER_MEMORY})
  endif()

  set_target_properties(DACOVIEWER_options PROPERTIES UNITY_BUILD ${DACOVIEWER_ENABLE_UNITY_BUILD})

  if(DACOVIEWER_ENABLE_PCH)
    target_precompile_headers(
      DACOVIEWER_options
      INTERFACE
      <vector>
      <string>
      <utility>)
  endif()

  if(DACOVIEWER_ENABLE_CACHE)
    include(cmake/Cache.cmake)
    DACOVIEWER_enable_cache()
  endif()

  include(cmake/StaticAnalyzers.cmake)
  if(DACOVIEWER_ENABLE_CLANG_TIDY)
    DACOVIEWER_enable_clang_tidy(DACOVIEWER_options ${DACOVIEWER_WARNINGS_AS_ERRORS})
  endif()

  if(DACOVIEWER_ENABLE_CPPCHECK)
    DACOVIEWER_enable_cppcheck(${DACOVIEWER_WARNINGS_AS_ERRORS} "" # override cppcheck options
    )
  endif()

  if(DACOVIEWER_ENABLE_COVERAGE)
    include(cmake/Tests.cmake)
    DACOVIEWER_enable_coverage(DACOVIEWER_options)
  endif()

  if(DACOVIEWER_WARNINGS_AS_ERRORS)
    check_cxx_compiler_flag("-Wl,--fatal-warnings" LINKER_FATAL_WARNINGS)
    if(LINKER_FATAL_WARNINGS)
      # This is not working consistently, so disabling for now
      # target_link_options(DACOVIEWER_options INTERFACE -Wl,--fatal-warnings)
    endif()
  endif()

  if(DACOVIEWER_ENABLE_HARDENING AND NOT DACOVIEWER_ENABLE_GLOBAL_HARDENING)
    include(cmake/Hardening.cmake)
    if(NOT SUPPORTS_UBSAN
       OR DACOVIEWER_ENABLE_SANITIZER_UNDEFINED
       OR DACOVIEWER_ENABLE_SANITIZER_ADDRESS
       OR DACOVIEWER_ENABLE_SANITIZER_THREAD
       OR DACOVIEWER_ENABLE_SANITIZER_LEAK)
      set(ENABLE_UBSAN_MINIMAL_RUNTIME FALSE)
    else()
      set(ENABLE_UBSAN_MINIMAL_RUNTIME TRUE)
    endif()
    DACOVIEWER_enable_hardening(DACOVIEWER_options OFF ${ENABLE_UBSAN_MINIMAL_RUNTIME})
  endif()

endmacro()
