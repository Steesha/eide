# Launch from Explorer without a console, while keeping ecc a console tool.
set_target_properties(eide PROPERTIES WIN32_EXECUTABLE TRUE)

# Explorer does not inherit the Visual Studio developer prompt. Record just
# the matching compiler and SDK library directories, not the user's PATH.
if(MSVC)
  # link.exe uses the SDK resource compiler when embedding the default
  # execution-level manifest, even for programs with no source resources.
  if(IS_ABSOLUTE "${CMAKE_RC_COMPILER}")
    get_filename_component(ecc_sdk_bin "${CMAKE_RC_COMPILER}" DIRECTORY)
  else()
    find_program(ecc_rc NAMES rc.exe)
    if(ecc_rc)
      get_filename_component(ecc_sdk_bin "${ecc_rc}" DIRECTORY)
    endif()
  endif()
  if(ecc_sdk_bin)
    set_property(SOURCE src/linker.cpp APPEND PROPERTY COMPILE_DEFINITIONS
                 "ECC_WINDOWS_SDK_BIN=\"${ecc_sdk_bin}\"")
  endif()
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
    set_property(SOURCE src/linker.cpp APPEND PROPERTY COMPILE_DEFINITIONS
                 "ECC_MSVC_LIB_DIRS=\"${ecc_link_dirs}\"")
  endif()
endif()

install(TARGETS eide ecc RUNTIME DESTINATION .)
install(FILES "${easy_config}" "${mcp_help}" DESTINATION .)
foreach(relative IN LISTS ecc_support_files)
  get_filename_component(folder "${relative}" DIRECTORY)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/support/${relative}" DESTINATION "support/${folder}")
endforeach()

include("${CMAKE_CURRENT_LIST_DIR}/WindowsRuntime.cmake")
# Separate architecture kits are built and installed by ECC_HOST_ECC.
install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/targets/" DESTINATION targets OPTIONAL)
