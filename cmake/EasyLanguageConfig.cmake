# MSBuild can convert non-ASCII paths to the active Windows code page.
# Report the evaluated target path as UTF-8 bytes without writing a sidecar.
if(CMAKE_SCRIPT_MODE_FILE AND DEFINED EASY_RUN_FILE)
  string(HEX "${EASY_RUN_FILE}" program)
  string(HEX "${EASY_RUN_ENTRY}" entry)
  message("ECC_TARGET=${EASY_RUN_TARGET} ${EASY_RUN_CONFIG} hex:${entry}")
  message("ECC_RUN=hex:${program}")
  return()
endif()

# Use with find_package(EasyLanguage CONFIG REQUIRED) in a project with CXX enabled.
# Only the host ecc, its native runtime and the C++ linker are needed here.
if(CMAKE_VERSION VERSION_LESS 3.20 OR NOT CMAKE_CXX_COMPILER_LOADED)
  message(FATAL_ERROR "EasyLanguage requires CMake 3.20 or later and project(... LANGUAGES CXX)")
endif()
if(CMAKE_CROSSCOMPILING)
  message(FATAL_ERROR "EasyLanguage currently emits native objects only. Use a host build of ecc.")
endif()

if(NOT EasyLanguage_COMPILER)
  set(EasyLanguage_COMPILER "${CMAKE_CURRENT_LIST_DIR}/ecc${CMAKE_EXECUTABLE_SUFFIX}")
endif()
if(NOT EXISTS "${EasyLanguage_COMPILER}")
  message(FATAL_ERROR "Set EasyLanguage_DIR to the directory containing ecc and EasyLanguageConfig.cmake")
endif()

function(_easy_query result)
  execute_process(COMMAND "${EasyLanguage_COMPILER}" ${ARGN} --json
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_VARIABLE value ERROR_VARIABLE errors RESULT_VARIABLE status ENCODING UTF-8)
  if(NOT status STREQUAL "0")
    message(FATAL_ERROR "ecc ${ARGN} failed (${status})\n${errors}")
  endif()
  set(${result} "${value}" PARENT_SCOPE)
endfunction()

function(_easy_array result data key)
  string(JSON count LENGTH "${data}" "${key}")
  set(paths)
  if(count GREATER 0)
    math(EXPR last "${count} - 1")
    foreach(index RANGE 0 ${last})
      string(JSON path GET "${data}" "${key}" ${index})
      if(path MATCHES "[;<>#\r\n]")
        message(FATAL_ERROR "Unsupported character in EasyLanguage build input: ${path}")
      endif()
      list(APPEND paths "${path}")
    endforeach()
  endif()
  set(${result} "${paths}" PARENT_SCOPE)
endfunction()

if(NOT TARGET EasyLanguage::Runtime)
  _easy_query(_easy_kit toolchain)
  string(JSON _easy_runtime GET "${_easy_kit}" runtime)
  string(JSON _easy_rpath GET "${_easy_kit}" rpath)
  string(JSON _easy_bits GET "${_easy_kit}" bits)
  string(JSON _easy_cpu GET "${_easy_kit}" architecture)
  _easy_array(_easy_libs "${_easy_kit}" libraries)
  if(NOT EXISTS "${_easy_runtime}")
    message(FATAL_ERROR "Missing EasyLanguage runtime next to ecc: ${_easy_runtime}")
  endif()
  math(EXPR _easy_cxx_bits "${CMAKE_SIZEOF_VOID_P} * 8")
  if(NOT _easy_bits EQUAL _easy_cxx_bits)
    message(FATAL_ERROR "ecc (${_easy_bits} bit) and the C++ toolchain (${_easy_cxx_bits} bit) must match")
  endif()
  # Native Windows can run x64 tools on an ARM64 host. The host CPU
  # and pointer width alone cannot tell which objects MSVC is linking.
  if(WIN32 AND (CMAKE_VS_PLATFORM_NAME OR MSVC_CXX_ARCHITECTURE_ID))
    set(_easy_platform "${CMAKE_VS_PLATFORM_NAME}")
    if(NOT _easy_platform)
      set(_easy_platform "${MSVC_CXX_ARCHITECTURE_ID}")
    endif()
    string(TOLOWER "${_easy_platform}" _easy_platform)
    if(_easy_cpu STREQUAL "x86_64")
      set(_easy_expected x64)
    elseif(_easy_cpu STREQUAL "arm64")
      set(_easy_expected ARM64)
    else()
      set(_easy_expected "${_easy_cpu}")
    endif()
    string(TOLOWER "${_easy_expected}" _easy_arch)
    if(NOT _easy_platform STREQUAL _easy_arch)
      message(FATAL_ERROR "ecc emits ${_easy_cpu} objects but MSVC targets ${_easy_platform}. Use a matching compiler or a new Visual Studio build directory with -A ${_easy_expected}.")
    endif()
  endif()
  if(APPLE AND CMAKE_OSX_ARCHITECTURES AND NOT CMAKE_OSX_ARCHITECTURES STREQUAL _easy_cpu)
    message(FATAL_ERROR "This ecc emits ${_easy_cpu} only, not ${CMAKE_OSX_ARCHITECTURES}")
  endif()
  add_library(EasyLanguage::Runtime INTERFACE IMPORTED GLOBAL)
  set_target_properties(EasyLanguage::Runtime PROPERTIES
    INTERFACE_LINK_LIBRARIES "${_easy_runtime};${_easy_libs}"
    EASY_RPATH "${_easy_rpath}")
endif()

function(_easy_add kind target)
  if(NOT arg_PROJECT OR arg_UNPARSED_ARGUMENTS OR arg_KEYWORDS_MISSING_VALUES)
    message(FATAL_ERROR "Expected ${target} PROJECT <path.eproj> [OUTPUT_NAME name] [DEPENDS ...] [MODULES ...] [DEFINITIONS ...]")
  endif()
  if(NOT target MATCHES "^[a-zA-Z0-9_][a-zA-Z0-9_.+-]*$")
    message(FATAL_ERROR "Use an ASCII CMake target identifier and OUTPUT_NAME for a display name")
  endif()
  if(NOT DEFINED arg_OUTPUT_NAME)
    set(arg_OUTPUT_NAME "${target}")
  endif()
  if(arg_OUTPUT_NAME STREQUAL "" OR arg_OUTPUT_NAME MATCHES "[/\\;<>#\r\n]" OR arg_OUTPUT_NAME MATCHES "^\\.\\.?$")
    message(FATAL_ERROR "Expected a file name for OUTPUT_NAME, got ${arg_OUTPUT_NAME}")
  endif()
  get_filename_component(entry "${arg_PROJECT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
  # The target and its configuration are not available during the scan.
  # Only forward literals. --scan also collects imports in inactive branches.
  set(definitions)
  set(scan_options)
  foreach(def IN LISTS arg_DEFINITIONS)
    string(REGEX REPLACE "^-D" "" def "${def}")
    if(NOT def STREQUAL "")
      list(APPEND definitions "${def}")
      if(NOT def MATCHES "\\$<")
        list(APPEND scan_options "-D${def}")
      endif()
    endif()
  endforeach()
  if(kind STREQUAL "module")
    list(APPEND scan_options --target win32)
  endif()
  _easy_query(info inputs "${entry}" --scan ${scan_options})
  string(JSON actual GET "${info}" kind)
  if(NOT actual STREQUAL kind)
    message(FATAL_ERROR "${entry} is a ${actual}, expected ${kind}")
  endif()
  _easy_array(inputs "${info}" inputs)
  set(sources ${inputs})
  list(FILTER sources INCLUDE REGEX "\\.([eE]([cC][cC]?|proj|frm|lib)?)$")
  # Re-discover transitive references when a declaration or module changes.
  # Resource and form data only have to invalidate the object itself.
  set(structure ${inputs})
  list(FILTER structure INCLUDE REGEX "\\.([eE]([cC][cC]?|proj|lib)?|[fF][nN][eE]|[nN][pP][kK])$")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${entry}" "${EasyLanguage_COMPILER}" ${structure})
  set(deps "${EasyLanguage_COMPILER}" ${inputs} ${arg_DEPENDS})
  set(options)
  foreach(module IN LISTS arg_MODULES)
    if(NOT TARGET "${module}" OR NOT kind STREQUAL "program")
      message(FATAL_ERROR "MODULES expects earlier easy_add_module targets on a program")
    endif()
    get_target_property(file "${module}" EASY_MODULE_FILE)
    if(NOT file)
      message(FATAL_ERROR "${module} is not an EasyLanguage module target")
    endif()
    list(APPEND options --module "${file}")
    list(APPEND deps "${module}" "${file}")
  endforeach()

  set(debug_option)
  if(kind STREQUAL "module")
    set(directory "${CMAKE_CURRENT_BINARY_DIR}/modules/$<CONFIG>")
    set(output "${directory}/${arg_OUTPUT_NAME}.ec")
    set(command export)
  else()
    set(directory "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${target}.easy/$<CONFIG>")
    set(output "${directory}/${target}${CMAKE_CXX_OUTPUT_EXTENSION}")
    set(command object)
    set(debug_option "$<$<CONFIG:Debug>:--debug>")
  endif()
  # Keep ECC-only definitions out of any C++ sources on the executable.
  # JOIN skips empty branches, including a completely inactive config.
  set(own "$<TARGET_GENEX_EVAL:${target},$<TARGET_PROPERTY:${target},EASY_DEFINITIONS>>")
  set(defines "${own}$<SEMICOLON>$<TARGET_PROPERTY:${target},COMPILE_DEFINITIONS>")
  set(flags "$<JOIN:${defines},$<SEMICOLON>-D>")
  list(APPEND options "$<$<NOT:$<STREQUAL:${flags},>>:-D${flags}>")
  # The entry is already in inputs. MAIN_DEPENDENCY would limit a shared
  # .eproj to one custom build rule, in particular in Visual Studio.
  set(workdir "${CMAKE_CURRENT_SOURCE_DIR}")
  if(WIN32 AND workdir MATCHES "^//")
    # cmd.exe cannot chdir to a UNC share. ecc receives absolute source paths.
    set(workdir "${CMAKE_CURRENT_BINARY_DIR}")
  endif()
  add_custom_command(OUTPUT "${output}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${directory}"
    COMMAND "${EasyLanguage_COMPILER}" "${command}" "${entry}" "${output}" --replace-output ${debug_option} ${options}
    DEPENDS ${deps}
    WORKING_DIRECTORY "${workdir}"
    COMMENT "ECC ${target} (${command})" VERBATIM COMMAND_EXPAND_LISTS)
  if(kind STREQUAL "module")
    add_custom_target("${target}" ALL DEPENDS "${output}" SOURCES ${sources})
    set_property(TARGET "${target}" PROPERTY EASY_MODULE_FILE "${output}")
  else()
    # A real executable target allows target_sources, target_link_libraries,
    # add_test, install, and $<TARGET_FILE:...> to work as usual.
    add_executable("${target}" "${output}" ${sources})
    set_target_properties("${target}" PROPERTIES LINKER_LANGUAGE CXX OUTPUT_NAME "${arg_OUTPUT_NAME}")
    target_link_libraries("${target}" PRIVATE EasyLanguage::Runtime)
    get_target_property(rpath EasyLanguage::Runtime EASY_RPATH)
    if(rpath)
      set_property(TARGET "${target}" APPEND PROPERTY BUILD_RPATH "${rpath}")
    endif()
    # Check exactly the same E sources, module files and target definitions.
    # There is no dependency on the executable, so checking never links it.
    add_custom_target("${target}_ecc_check"
      COMMAND "${EasyLanguage_COMPILER}" check "${entry}" ${options}
      DEPENDS ${deps}
      WORKING_DIRECTORY "${workdir}"
      COMMENT "ECC ${target} (check)" VERBATIM COMMAND_EXPAND_LISTS)
    # Report the entry and the actual generator-specific path even after a
    # no-op build. The IDE verifies the requested target before launching.
    if(CMAKE_GENERATOR MATCHES "^Visual Studio")
      add_custom_target("${target}_ecc_path"
        COMMAND "${CMAKE_COMMAND}" "-DEASY_RUN_FILE=$<TARGET_FILE:${target}>"
          "-DEASY_RUN_TARGET=${target}" "-DEASY_RUN_CONFIG=$<CONFIG>" "-DEASY_RUN_ENTRY=${entry}"
          -P "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
        DEPENDS "${target}" VERBATIM)
    else()
      add_custom_target("${target}_ecc_path"
        COMMAND "${CMAKE_COMMAND}" -E echo "ECC_TARGET=${target} $<CONFIG> ${entry}"
        COMMAND "${CMAKE_COMMAND}" -E echo "ECC_RUN=$<TARGET_FILE:${target}>"
        DEPENDS "${target}" VERBATIM)
    endif()
  endif()
  set_property(TARGET "${target}" PROPERTY EASY_PROJECT "${entry}")
  set_property(TARGET "${target}" PROPERTY EASY_DEFINITIONS "${definitions}")
  message(STATUS "EasyLanguage ${kind} ${target} | ${entry}")
endfunction()

# Parse before forwarding arguments so quoted expressions returning lists
# (for example "$<$<CONFIG:Debug>:A=1;B=2>") retain their argument boundaries.
function(easy_add_executable target)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "PROJECT;OUTPUT_NAME" "DEPENDS;MODULES;DEFINITIONS")
  _easy_add(program "${target}")
endfunction()
function(easy_add_module target)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "PROJECT;OUTPUT_NAME" "DEPENDS;MODULES;DEFINITIONS")
  _easy_add(module "${target}")
endfunction()
