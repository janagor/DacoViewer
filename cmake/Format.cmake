function(dacoviewer_enable_formatting)
  find_program(CLANG_FORMAT clang-format REQUIRED)
  file(GLOB_RECURSE sources CONFIGURE_DEPENDS
       "include/*.h" "src/*.cpp" "src/*.h" "test/*.cpp" "fuzz_test/*.cpp" "benchmarks/*.cpp")
  add_custom_target(format COMMAND "${CLANG_FORMAT}" -i ${sources} VERBATIM)
  add_custom_target(check-format COMMAND "${CLANG_FORMAT}" --dry-run -Werror ${sources} VERBATIM)
endfunction()
