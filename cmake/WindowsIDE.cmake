# Launch from Explorer without a console, while keeping ecc a console tool.
set_target_properties(eide PROPERTIES WIN32_EXECUTABLE TRUE)

# Explorer does not inherit the Visual Studio developer prompt. Record just
# the matching compiler and SDK library directories, not the user's PATH.
if(MSVC)
  set(ecc_link_dirs)
  foreach(name IN ITEMS vcruntime ucrt user32)
    find_library(ECC_MSVC_${name} NAMES ${name} HINTS ENV LIB ${CMAKE_CXX_IMPLICIT_LINK_DIRECTORIES})
    if(ECC_MSVC_${name})
      get_filename_component(dir "${ECC_MSVC_${name}}" DIRECTORY)
      list(APPEND ecc_link_dirs "${dir}")
    endif()
  endforeach()
  if(ecc_link_dirs)
    list(REMOVE_DUPLICATES ecc_link_dirs)
    list(JOIN ecc_link_dirs "|" ecc_link_dirs)
    set_property(SOURCE src/compiler.cpp APPEND PROPERTY COMPILE_DEFINITIONS
                 "ECC_MSVC_LIB_DIRS=\"${ecc_link_dirs}\"")
  endif()
endif()

install(TARGETS eide ecc ert eproject RUNTIME DESTINATION . ARCHIVE DESTINATION .)
install(FILES "${easy_config}" DESTINATION .)
install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/support/" DESTINATION support)

# Install both the runtime DLLs and import libraries. An installed ecc must
# still link programs after the original Qt development tree is removed.
set(ecc_qt_modules Core Network Gui Widgets PrintSupport Sql Xml)
if(TARGET Qt5::Multimedia)
  list(APPEND ecc_qt_modules Multimedia)
endif()
foreach(module IN LISTS ecc_qt_modules)
  set(target Qt5::${module})
  install(FILES "$<TARGET_LINKER_FILE:${target}>" DESTINATION lib)
  get_target_property(kind ${target} TYPE)
  if(kind STREQUAL "SHARED_LIBRARY")
    install(FILES "$<TARGET_FILE:${target}>" DESTINATION .)
  endif()
  foreach(plugin IN LISTS Qt5${module}_PLUGINS)
    get_target_property(group ${plugin} QT_PLUGIN_TYPE)
    if(group MATCHES "^(platforms|styles|printsupport|imageformats|audio|mediaservice|playlistformats|bearer|sqldrivers)$")
      install(FILES "$<TARGET_FILE:${plugin}>" DESTINATION "${group}")
    endif()
  endforeach()
endforeach()
