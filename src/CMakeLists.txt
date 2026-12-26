add_library(dacoviewer_core STATIC core/range.cpp core/source.cpp core/cursor.cpp formats/analysis.cpp formats/drl.cpp)
add_library(dacoviewer::core ALIAS dacoviewer_core)
target_include_directories(dacoviewer_core PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_compile_features(dacoviewer_core PUBLIC cxx_std_20)
target_link_libraries(dacoviewer_core PRIVATE DACOVIEWER_options DACOVIEWER_warnings)

add_library(dacoviewer_native STATIC platform/native/file.cpp)
target_include_directories(dacoviewer_native PUBLIC platform/native)
target_link_libraries(dacoviewer_native PUBLIC dacoviewer::core PRIVATE DACOVIEWER_options DACOVIEWER_warnings)

if(DACOVIEWER_WITH_DACOEXEC)
  target_link_libraries(dacoviewer_core PRIVATE dacoexec::dacoexec)
  target_compile_definitions(dacoviewer_core PRIVATE DACOVIEWER_CODEC)
endif()
