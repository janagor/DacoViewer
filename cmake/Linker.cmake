macro(DacoViewer_configure_linker project_name)
  set(DacoViewer_USER_LINKER_OPTION
      "DEFAULT"
      CACHE STRING "Linker to be used")
  set(DacoViewer_USER_LINKER_OPTION_VALUES
      "DEFAULT"
      "SYSTEM"
      "LLD"
      "GOLD"
      "BFD"
      "MOLD"
      "SOLD"
      "APPLE_CLASSIC"
      "MSVC")
  set_property(CACHE DacoViewer_USER_LINKER_OPTION PROPERTY STRINGS ${DacoViewer_USER_LINKER_OPTION_VALUES})
  list(
    FIND
    DacoViewer_USER_LINKER_OPTION_VALUES
    ${DacoViewer_USER_LINKER_OPTION}
    DacoViewer_USER_LINKER_OPTION_INDEX)

  if(${DacoViewer_USER_LINKER_OPTION_INDEX} EQUAL -1)
    message(
      STATUS
        "Using custom linker: '${DacoViewer_USER_LINKER_OPTION}', explicitly supported entries are ${DacoViewer_USER_LINKER_OPTION_VALUES}"
    )
  endif()

  set_target_properties(${project_name} PROPERTIES LINKER_TYPE "${DacoViewer_USER_LINKER_OPTION}")
endmacro()
