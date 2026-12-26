# CMake-script regression tests for cmake/Sanitizers.cmake (issue #141).
add_test(NAME cmake.sanitizers.apple_excludes_leak
         COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/test_sanitizers_apple_excludes_leak.cmake)
add_test(NAME cmake.sanitizers.non_apple_includes_leak
         COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/test_sanitizers_non_apple_includes_leak.cmake)

add_executable(tests tests.cpp)
add_executable(constexpr_tests constexpr_tests.cpp)
add_executable(relaxed_constexpr_tests constexpr_tests.cpp)
target_compile_definitions(relaxed_constexpr_tests PRIVATE CATCH_CONFIG_RUNTIME_STATIC_REQUIRE)
foreach(target IN ITEMS tests constexpr_tests relaxed_constexpr_tests)
  target_link_libraries(${target} PRIVATE dacoviewer::core DACOVIEWER_options DACOVIEWER_warnings Catch2::Catch2WithMain)
  DACOVIEWER_configure_linker(${target})
  catch_discover_tests(${target} TEST_PREFIX "${target}.")
endforeach()
target_link_libraries(tests PRIVATE dacoviewer_native)
target_sources(tests PRIVATE analysis.cpp)
