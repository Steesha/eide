find_package(Qt5 REQUIRED COMPONENTS Test)
add_executable(e_driver_tests tests/driver.cpp)
target_link_libraries(e_driver_tests PRIVATE edriver)
add_test(NAME driver COMMAND e_driver_tests)
add_executable(e_catalog_tests tests/catalog.cpp)
target_link_libraries(e_catalog_tests PRIVATE eproject)
add_test(NAME core_catalog COMMAND e_catalog_tests)
add_executable(e_completion_tests tests/completion.cpp)
target_link_libraries(e_completion_tests PRIVATE elanguage)
add_test(NAME completion COMMAND e_completion_tests)

add_executable(e_tests tests/core.cpp
    tests/core/fixtures.cpp tests/core/language.cpp tests/core/project.cpp
    tests/core/modules.cpp tests/core/macros.cpp tests/core/foreign.cpp
    tests/core/values.cpp tests/core/compiler.cpp tests/core/controls.cpp
    tests/core/examples.cpp tests/core/images.cpp tests/core/libraries.cpp
    tests/core/library_text.cpp tests/core/library_math.cpp
    tests/core/dependencies.cpp tests/core/legacy.cpp)
target_link_libraries(e_tests PRIVATE efront)
add_library(e_foreign_fixture SHARED tests/foreign_fixture.cpp)
target_compile_definitions(e_tests PRIVATE "ECC_FOREIGN_FIXTURE=\"$<TARGET_FILE:e_foreign_fixture>\"")
add_dependencies(e_tests ecc e_foreign_fixture)
add_test(NAME core COMMAND e_tests WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
add_executable(e_port_tests tests/ports.cpp)
set(ecc_integration_ports
    accordion advancedtabs btdownload cncnv directx downlib drop eapi editcontrol ewizard film iconv
    iext iext2extras imagegroups internet isapi java mmedia mixer office ogrelib opengl phone pop3 range recording regex retired richedit
    processor request shellex sock speech support twain wnet xmlrpc xp
)
foreach(port IN LISTS ecc_integration_ports ecc_native_ports)
  target_sources(e_port_tests PRIVATE tests/port_${port}.cpp)
endforeach()
target_link_libraries(e_port_tests PRIVATE efront Qt5::Network)
if(TARGET Qt5::Multimedia)
  target_compile_definitions(e_port_tests PRIVATE ECC_HAS_AUDIO=1)
endif()
if(ecc_jni)
  target_compile_definitions(e_port_tests PRIVATE ECC_HAS_JNI=1)
endif()
add_dependencies(e_port_tests ecc)
add_test(NAME native_ports COMMAND e_port_tests WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(native_ports PROPERTIES TIMEOUT 480 ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;ECC_DISABLE_RECORDING=1;ECC_DISABLE_MIXER=1;ECC_DISABLE_MIDI=1")
add_test(NAME cmake_support COMMAND "${CMAKE_COMMAND}" "-DKIT=$<TARGET_FILE_DIR:ecc>"
    "-DGENERATOR=${CMAKE_GENERATOR}" "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake_support.cmake")
set_tests_properties(cmake_support PROPERTIES TIMEOUT 240)
add_executable(e_class_tests tests/classes.cpp)
target_link_libraries(e_class_tests PRIVATE efront)
add_dependencies(e_class_tests ecc)
add_test(NAME classes COMMAND e_class_tests WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
add_executable(e_architecture_tests tests/architecture.cpp)
target_link_libraries(e_architecture_tests PRIVATE eproject)
add_test(NAME architecture COMMAND e_architecture_tests WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
add_executable(e_preprocessor_tests tests/preprocessor.cpp)
target_link_libraries(e_preprocessor_tests PRIVATE eproject)
add_test(NAME preprocessor COMMAND e_preprocessor_tests WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
add_executable(e_conditional_deps_tests tests/conditional_deps.cpp)
target_link_libraries(e_conditional_deps_tests PRIVATE eproject)
add_test(NAME conditional_deps COMMAND e_conditional_deps_tests WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
add_executable(e_cmake_tests tests/cmake.cpp)
target_link_libraries(e_cmake_tests PRIVATE eproject)
add_dependencies(e_cmake_tests ecc)
add_test(NAME cmake_project COMMAND e_cmake_tests "${CMAKE_COMMAND}" "${CMAKE_GENERATOR}"
         WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(cmake_project PROPERTIES TIMEOUT 240)
add_executable(e_runtime_values_tests tests/runtime_values.cpp)
target_link_libraries(e_runtime_values_tests PRIVATE ert_values eproject)
add_test(NAME runtime_values COMMAND e_runtime_values_tests)

add_executable(e_control_tests tests/controls.cpp)
target_link_libraries(e_control_tests PRIVATE ert Qt5::Widgets)
target_include_directories(e_control_tests PRIVATE src)
add_test(NAME native_controls COMMAND e_control_tests)
set_tests_properties(native_controls PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
add_executable(e_editor_tests tests/editor_model.cpp)
target_link_libraries(e_editor_tests PRIVATE eeditor)
add_test(NAME editor_model COMMAND e_editor_tests)
set_tests_properties(editor_model PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)

add_executable(e_ui_tests tests/ui.cpp
    tests/ui/designer.cpp tests/ui/language.cpp tests/ui/tables.cpp
    tests/ui/flow.cpp tests/ui/input.cpp tests/ui/projects.cpp
    tests/ui/navigation.cpp tests/ui/libraries.cpp tests/ui/dependencies.cpp
    tests/ui/debugger.cpp tests/ui/cmake.cpp tests/ui/launch.cpp)
target_link_libraries(e_ui_tests PRIVATE eclassic Qt5::Test)
add_dependencies(e_ui_tests ecc)
add_test(NAME ui COMMAND e_ui_tests WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
add_test(NAME ui_tables_hidpi COMMAND e_ui_tests --scaled-tables WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(ui_tables_hidpi PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=2" TIMEOUT 60)
add_test(NAME cmake_ide COMMAND e_ui_tests --cmake "${CMAKE_GENERATOR}" WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(cmake_ide PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 240)
set(ecc_windows_bits 32 64)
set(ecc_windows_cpus x86 x86_64)
foreach(bits cpu IN ZIP_LISTS ecc_windows_bits ecc_windows_cpus)
  set(kit "${CMAKE_CURRENT_BINARY_DIR}/targets/Windows-${cpu}")
  if(EXISTS "${kit}/ert.lib" AND (WIN32 OR EXISTS "${kit}/lib/msvc/kernel32.lib"))
    add_test(NAME cmake_win${bits} COMMAND e_ui_tests --cmake-win${bits}
        "${CMAKE_SOURCE_DIR}/examples/源码模块/示例.eproj" WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    set_tests_properties(cmake_win${bits} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 240)
  endif()
endforeach()
set_tests_properties(ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
foreach(transport IN ITEMS mcp mcp_http)
    add_executable(e_${transport}_tests tests/${transport}.cpp)
    target_link_libraries(e_${transport}_tests PRIVATE eclassic Qt5::Test)
    add_dependencies(e_${transport}_tests ecc)
    add_test(NAME ${transport} COMMAND e_${transport}_tests WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    set_tests_properties(${transport} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endforeach()
set(json_example "${CMAKE_CURRENT_SOURCE_DIR}/examples/JSON")
add_test(NAME json_module COMMAND ecc run "${json_example}/自检.eproj")
set_tests_properties(json_module PROPERTIES TIMEOUT 90 ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    PASS_REGULAR_EXPRESSION "JSON 自检 [1-9][0-9]* 失败 0")
add_test(NAME json_native COMMAND "${CMAKE_COMMAND}" "-DECC=$<TARGET_FILE:ecc>"
    "-DINPUT=${json_example}/模块/JSON.eproj" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_ir.cmake")
add_test(NAME json_legacy_module COMMAND ecc check "${json_example}/模块/JSON.eproj" --target legacy)
add_test(NAME json_legacy_app COMMAND ecc check "${json_example}/自检.eproj" --target legacy)
set(http_example "${CMAKE_CURRENT_SOURCE_DIR}/examples/HTTP")
add_test(NAME http_native COMMAND "${CMAKE_COMMAND}" "-DECC=$<TARGET_FILE:ecc>"
    "-DINPUT=${http_example}/自检.eproj" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_ir.cmake")
set(dom_example "${CMAKE_CURRENT_SOURCE_DIR}/examples/DOM")
add_test(NAME dom_module COMMAND ecc run "${dom_example}/自检.eproj")
set_tests_properties(dom_module PROPERTIES TIMEOUT 90 ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    PASS_REGULAR_EXPRESSION "DOM 自检 [1-9][0-9]* 失败 0")
add_test(NAME dom_native COMMAND "${CMAKE_COMMAND}" "-DECC=$<TARGET_FILE:ecc>"
    "-DINPUT=${dom_example}/模块/DOM.eproj" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_ir.cmake")
add_test(NAME dom_legacy_module COMMAND ecc check "${dom_example}/模块/DOM.eproj" --target legacy)
add_test(NAME dom_legacy_app COMMAND ecc check "${dom_example}/自检.eproj" --target legacy)
set(startup_app "${CMAKE_CURRENT_SOURCE_DIR}/examples/精易初始化/自检.eproj")
add_test(NAME startup_check COMMAND ecc check "${startup_app}" --target win32 --keep-going)
set(foreign_windows "${CMAKE_CURRENT_SOURCE_DIR}/tests/foreign_windows.ecc")
foreach(bits IN LISTS ecc_windows_bits)
  add_test(NAME foreign_check_win${bits} COMMAND ecc check "${foreign_windows}" --target win${bits} --keep-going)
endforeach()
if(WIN32)
  foreach(bits cpu IN ZIP_LISTS ecc_windows_bits ecc_windows_cpus)
    math(EXPR pointer_bytes "${bits} / 8")
    if(CMAKE_SIZEOF_VOID_P EQUAL pointer_bytes OR EXISTS "${CMAKE_CURRENT_BINARY_DIR}/targets/Windows-${cpu}/ert.lib")
      add_test(NAME foreign_win${bits} COMMAND ecc run "${foreign_windows}" --target win${bits})
      set_tests_properties(foreign_win${bits} PROPERTIES TIMEOUT 90 ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
          PASS_REGULAR_EXPRESSION "Windows 参数自检通过 ${pointer_bytes}")
      add_test(NAME startup_win${bits} COMMAND ecc run "${startup_app}" --target win${bits})
      set_tests_properties(startup_win${bits} PROPERTIES TIMEOUT 90 ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
          PASS_REGULAR_EXPRESSION "初始化通过 [1-9][0-9]* [0-9]+ [1-9][0-9]* [0-9]+ 936 1048576")
    endif()
  endforeach()
endif()
set(ECC_JINGYI_MODULE "" CACHE FILEPATH "Optional Win32 source module project used by the JingYi integration test")
if(ECC_JINGYI_MODULE)
  if(NOT EXISTS "${ECC_JINGYI_MODULE}")
    message(FATAL_ERROR "Missing ECC_JINGYI_MODULE: ${ECC_JINGYI_MODULE}")
  endif()
  set(jingyi_source "${CMAKE_CURRENT_SOURCE_DIR}/tests/jingyi_native.ecc")
  # Include unreferenced procedures, independently of the consumer tests.
  add_test(NAME jingyi_module_x86 COMMAND e_mcp_tests --module-x86 "${ECC_JINGYI_MODULE}")
  set_tests_properties(jingyi_module_x86 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 150)
  add_test(NAME jingyi_check COMMAND ecc check "${jingyi_source}" --target win32 --module "${ECC_JINGYI_MODULE}")
  set(jingyi_windows "${CMAKE_CURRENT_SOURCE_DIR}/tests/jingyi_windows.ecc")
  add_test(NAME jingyi_windows_check COMMAND ecc check "${jingyi_windows}" --target win32 --module "${ECC_JINGYI_MODULE}")
  if(WIN32 AND (CMAKE_SIZEOF_VOID_P EQUAL 4 OR EXISTS "${CMAKE_CURRENT_BINARY_DIR}/targets/Windows-x86/ert.lib"))
    add_test(NAME jingyi_windows_win32 COMMAND ecc run "${jingyi_windows}" --target win32 --module "${ECC_JINGYI_MODULE}")
    set_tests_properties(jingyi_windows_win32 PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        PASS_REGULAR_EXPRESSION "精易系统接口 [1-9][0-9]* 失败 0")
  endif()
  add_test(NAME jingyi_native COMMAND "${CMAKE_COMMAND}" "-DECC=$<TARGET_FILE:ecc>"
      "-DINPUT=${jingyi_source}" "-DMODULE=${ECC_JINGYI_MODULE}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_ir.cmake")
  add_test(NAME jingyi_json_native COMMAND "${CMAKE_COMMAND}" "-DECC=$<TARGET_FILE:ecc>"
      "-DINPUT=${json_example}/自检.ecc" "-DMODULE=${ECC_JINGYI_MODULE}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_ir.cmake")
  add_test(NAME jingyi_http_native COMMAND "${CMAKE_COMMAND}" "-DECC=$<TARGET_FILE:ecc>"
      "-DINPUT=${http_example}/自检.ecc" "-DMODULE=${ECC_JINGYI_MODULE}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_ir.cmake")
  if(WIN32)
    foreach(cpu IN ITEMS win32 win64)
      add_test(NAME jingyi_${cpu} COMMAND ecc run "${jingyi_source}" --target ${cpu} --module "${ECC_JINGYI_MODULE}")
      set_tests_properties(jingyi_${cpu} PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
          PASS_REGULAR_EXPRESSION "精易源码自检 [1-9][0-9]* 失败 0")
      add_test(NAME jingyi_f5_${cpu} COMMAND e_ui_tests --f5 ${cpu} "${jingyi_source}"
          --module "${ECC_JINGYI_MODULE}")
      set_tests_properties(jingyi_f5_${cpu} PROPERTIES TIMEOUT 180 ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
          FAIL_REGULAR_EXPRESSION "界面测试失败"
          PASS_REGULAR_EXPRESSION "精易源码自检 [1-9][0-9]* 失败 0[\r\n]+执行完毕，退出码 0")
      add_test(NAME jingyi_json_${cpu} COMMAND ecc run "${json_example}/自检.ecc"
          --target ${cpu} --module "${ECC_JINGYI_MODULE}")
      set_tests_properties(jingyi_json_${cpu} PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
          PASS_REGULAR_EXPRESSION "JSON 自检 [1-9][0-9]* 失败 0")
      add_test(NAME jingyi_http_${cpu} COMMAND e_port_tests request WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
      set_tests_properties(jingyi_http_${cpu} PROPERTIES TIMEOUT 120 ENVIRONMENT
          "QT_QPA_PLATFORM=offscreen;ECC_REQUEST_TEST_MODULE=${ECC_JINGYI_MODULE};ECC_REQUEST_TEST_TARGET=${cpu}")
    endforeach()
  endif()
endif()
if(APPLE)
  add_dependencies(e_mcp_tests app)
  add_test(NAME mcp_bundle COMMAND e_mcp_tests --installed-kit "$<TARGET_FILE:eide_app>"
      "${CMAKE_CURRENT_SOURCE_DIR}/examples/循环求和/循环求和.eproj")
  set_tests_properties(mcp_bundle PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
endif()
if(WIN32 AND MSVC AND TARGET Qt5::QOffscreenIntegrationPlugin)
  add_test(NAME windows_install COMMAND "${CMAKE_COMMAND}"
      "-DBUILD=${CMAKE_BINARY_DIR}" "-DCONFIG=$<CONFIG>" "-DPOINTER_SIZE=${CMAKE_SIZEOF_VOID_P}"
      "-DMCP_TEST=$<TARGET_FILE:e_mcp_tests>" "-DMCP_HTTP_TEST=$<TARGET_FILE:e_mcp_http_tests>"
      "-DUI_TEST=$<TARGET_FILE:e_ui_tests>" "-DQT_TEST=$<TARGET_FILE:Qt5::Test>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_install.cmake")
  set_tests_properties(windows_install PROPERTIES TIMEOUT 150)
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/installed/e")
  add_test(NAME original_files COMMAND ecc verify installed/e --disk WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
  set_tests_properties(original_files PROPERTIES TIMEOUT 240)
endif()
