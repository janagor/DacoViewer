add_executable(analyzer analyzer.cpp)
target_link_libraries(analyzer PRIVATE dacoviewer::core DACOVIEWER_options)
set_target_properties(analyzer PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
target_link_options(analyzer PRIVATE --no-entry -sMODULARIZE=1 -sEXPORT_NAME=createAnalyzer
  -sENVIRONMENT=worker -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=134217728
  -sSTACK_SIZE=1048576 -sEXPORTED_FUNCTIONS=_malloc,_free -sEXPORTED_RUNTIME_METHODS=HEAPU8,ccall -sASYNCIFY=1 -sASYNCIFY_STACK_SIZE=262144)
configure_file(analysis-worker.js "${PROJECT_BINARY_DIR}/analysis-worker.js" COPYONLY)
