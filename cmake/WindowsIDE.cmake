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

install(TARGETS eide ecc RUNTIME DESTINATION .)
install(FILES "${easy_config}" DESTINATION .)
install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/support/" DESTINATION support)

include("${CMAKE_CURRENT_LIST_DIR}/WindowsRuntime.cmake")
# Separate architecture kits are built and installed by ECC_HOST_ECC.
install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/targets/" DESTINATION targets OPTIONAL)
