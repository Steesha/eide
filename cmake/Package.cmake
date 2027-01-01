# Consumers can point EasyLanguage_DIR at the same folder as ecc.
set(easy_config "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EasyLanguageConfig.cmake")
configure_file("${easy_config}" EasyLanguageConfig.cmake COPYONLY)
set(mcp_help "${CMAKE_CURRENT_SOURCE_DIR}/docs/MCP.md")
configure_file("${mcp_help}" MCP.md COPYONLY)
if(NOT WIN32)
  set(easy_windows "${CMAKE_CURRENT_BINARY_DIR}/EasyLanguageWindows.cmake")
  configure_file(cmake/EasyLanguageWindows.cmake.in "${easy_windows}" @ONLY)
endif()
foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
  configure_file("${easy_config}" "${config}/EasyLanguageConfig.cmake" COPYONLY)
  configure_file("${mcp_help}" "${config}/MCP.md" COPYONLY)
  if(NOT WIN32)
    configure_file("${easy_windows}" "${config}/EasyLanguageWindows.cmake" COPYONLY)
  endif()
endforeach()

# Ship the matching runtime source for read-only navigation. No external
# SDK, project files or generated lookup tables are needed by the viewer.
get_target_property(runtime_sources ert SOURCES)
get_target_property(value_sources ert_values SOURCES)
list(APPEND runtime_sources ${value_sources})
# Cross-target navigation also needs the implementation of Windows-only
# interfaces when the IDE itself is running on macOS or Linux.
if(NOT WIN32)
    list(APPEND runtime_sources src/libs/automation_win.cpp)
endif()
# Include the inline definitions used by runtime translation units. Only
# these files may be followed by the IDE's native source browser.
file(GLOB runtime_headers CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "src/platform/*.hpp" "src/libs/*.hpp" "src/runtime/*.hpp" "src/rt*.hpp")
list(APPEND runtime_sources ${runtime_headers} src/gb18030.hpp src/expressions.cpp src/flow.cpp
    src/ir/builtins.hpp ${ecc_builtin_sources})
set(runtime_files)
foreach(source IN LISTS runtime_sources)
    if(source MATCHES "^src/((platform/|libs/|runtime/|ir/)?[^/]+[.](cpp|hpp|mm))$")
        set(relative "${CMAKE_MATCH_1}")
        list(APPEND runtime_files "${relative}")
        ecc_stage_source("${source}" "runtime/${relative}")
    endif()
endforeach()
list(REMOVE_DUPLICATES runtime_files)
list(JOIN runtime_files "," runtime_files)
set_property(SOURCE src/native_source.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    "ECC_RUNTIME_FILES=\"${runtime_files}\"")

get_target_property(ecc_support_files ert ECC_SUPPORT_FILES)
list(REMOVE_DUPLICATES ecc_support_files)
if(WIN32)
  target_link_libraries(ecc PRIVATE shell32)
  target_link_libraries(eide PRIVATE shell32)
  include(cmake/WindowsIDE.cmake)
endif()
if(APPLE)
  add_executable(eide_app MACOSX_BUNDLE src/ide.cpp)
  target_link_libraries(eide_app PRIVATE eclassic)
  set_target_properties(eide_app PROPERTIES OUTPUT_NAME "易语言"
      MACOSX_BUNDLE_GUI_IDENTIFIER "dev.ecc.eide"
      MACOSX_BUNDLE_BUNDLE_NAME "易语言")
  foreach(relative IN LISTS ecc_support_files)
    set(staged "${CMAKE_CURRENT_BINARY_DIR}/support/${relative}")
    get_filename_component(folder "${relative}" DIRECTORY)
    set_source_files_properties("${staged}" PROPERTIES
        HEADER_FILE_ONLY TRUE MACOSX_PACKAGE_LOCATION "MacOS/support/${folder}")
    target_sources(eide_app PRIVATE "${staged}")
  endforeach()
  # Let Finder offer this application for Easy Language documents, without
  # claiming ownership of file associations set by the user.
  set(ECC_DOCUMENTS [=[
      [
        {"CFBundleTypeName":"易程序","CFBundleTypeRole":"Editor","CFBundleTypeExtensions":["e"],"LSHandlerRank":"Alternate"},
        {"CFBundleTypeName":"易模块","CFBundleTypeRole":"Editor","CFBundleTypeExtensions":["ec"],"LSHandlerRank":"Alternate"},
        {"CFBundleTypeName":"易工程","CFBundleTypeRole":"Editor","CFBundleTypeExtensions":["eproj"],"LSHandlerRank":"Alternate"},
        {"CFBundleTypeName":"易源码","CFBundleTypeRole":"Editor","CFBundleTypeExtensions":["ecc"],"LSHandlerRank":"Alternate"}
      ]]=])
  string(REPLACE "\n" "" ECC_DOCUMENTS "${ECC_DOCUMENTS}")
  add_custom_target(app ALL
      COMMAND /usr/bin/plutil -replace CFBundleDocumentTypes -json "${ECC_DOCUMENTS}"
              "$<TARGET_BUNDLE_DIR:eide_app>/Contents/Info.plist"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:ecc> $<TARGET_FILE:ert> $<TARGET_FILE:eproject> "${easy_config}" "${easy_windows}" "${mcp_help}"
              "$<TARGET_FILE_DIR:eide_app>/"
      DEPENDS eide_app ecc ert VERBATIM)
endif()
