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

if(DACOVIEWER_WITH_DACOEXEC)
  target_compile_definitions(tests PRIVATE DACOVIEWER_CODEC)
  add_executable(codec_consumer consumer.cpp)
  target_include_directories(codec_consumer PRIVATE "${PROJECT_SOURCE_DIR}/include")
  target_link_libraries(codec_consumer PRIVATE dacoexec::dacoexec)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(codec_consumer PRIVATE -fno-exceptions)
  endif()
  add_test(NAME codec.consumer COMMAND codec_consumer)
endif()

if(DACOVIEWER_WITH_DACOEXEC)
  add_executable(snapshot_v1 snapshot.cpp)
  target_link_libraries(snapshot_v1 PRIVATE dacoviewer::core DACOVIEWER_options)
  add_test(NAME corpus.v1 COMMAND snapshot_v1)
endif()
