macro(DACOVIEWER_configure_linker project_name)
  set(DACOVIEWER_USER_LINKER_OPTION
      "DEFAULT"
      CACHE STRING "Linker to be used")
  set(DACOVIEWER_USER_LINKER_OPTION_VALUES
      "DEFAULT"
      "SYSTEM"
      "LLD"
      "GOLD"
      "BFD"
      "MOLD"
      "SOLD"
      "APPLE_CLASSIC"
      "MSVC")
  set_property(CACHE DACOVIEWER_USER_LINKER_OPTION PROPERTY STRINGS ${DACOVIEWER_USER_LINKER_OPTION_VALUES})
  list(
    FIND
    DACOVIEWER_USER_LINKER_OPTION_VALUES
    ${DACOVIEWER_USER_LINKER_OPTION}
    DACOVIEWER_USER_LINKER_OPTION_INDEX)

  if(${DACOVIEWER_USER_LINKER_OPTION_INDEX} EQUAL -1)
    message(
      STATUS
        "Using custom linker: '${DACOVIEWER_USER_LINKER_OPTION}', explicitly supported entries are ${DACOVIEWER_USER_LINKER_OPTION_VALUES}"
    )
  endif()

  set_target_properties(${project_name} PROPERTIES LINKER_TYPE "${DACOVIEWER_USER_LINKER_OPTION}")
endmacro()
