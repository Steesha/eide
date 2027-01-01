cmake_minimum_required(VERSION 3.20)
project(ECC LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(APPLE)
  list(APPEND CMAKE_PREFIX_PATH /opt/homebrew/opt/qt@5 /usr/local/opt/qt@5
       /opt/homebrew/opt/llvm /usr/local/opt/llvm)
endif()
find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets Network PrintSupport Sql Xml)
find_package(Qt5Multimedia 5.15 QUIET HINTS "${Qt5_DIR}/../Qt5Multimedia")
if(NOT WIN32)
    find_package(SDL2 2.0.9 QUIET CONFIG HINTS /opt/homebrew/opt/sdl2 /usr/local/opt/sdl2)
    if(NOT TARGET SDL2::SDL2)
        find_package(Qt5Gamepad 5.15 QUIET HINTS "${Qt5_DIR}/../Qt5Gamepad")
    endif()
endif()
set(ECC_HOST_ECC "" CACHE FILEPATH "Existing host ecc for a runtime-only Windows build")
if(ECC_HOST_ECC)
    if(NOT MSVC OR NOT EXISTS "${ECC_HOST_ECC}")
        message(FATAL_ERROR "Use an existing ECC_HOST_ECC with an MSVC target toolchain")
    endif()
    if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "ARM64")
        set(ecc_cpu arm64)
    elseif(CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "ARM")
        set(ecc_cpu arm)
    elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
        set(ecc_cpu x86)
    else()
        set(ecc_cpu x86_64)
    endif()
    set(ecc_runtime_target "Windows-${ecc_cpu}")
    message(STATUS "Building ${ecc_runtime_target} runtime with ${ECC_HOST_ECC}")
else()
    find_package(LLVM REQUIRED CONFIG)
    message(STATUS "Building with LLVM ${LLVM_PACKAGE_VERSION} and Qt ${Qt5Core_VERSION}")
endif()
find_path(ECC_BOOST_INCLUDE_DIR boost/multiprecision/cpp_int.hpp REQUIRED HINTS /opt/homebrew/include /usr/local/include)
add_compile_definitions(QT_NO_KEYWORDS)
if(MSVC)
  add_compile_options(/utf-8 /W4)
  # Some prebuilt LLVM packages embed the build machine's absolute path to
  # the Visual Studio DIA SDK. Use the active toolchain's copy if necessary.
  if(TARGET LLVMDebugInfoPDB)
    get_target_property(pdb_deps LLVMDebugInfoPDB INTERFACE_LINK_LIBRARIES)
    foreach(dep IN LISTS pdb_deps)
      if(dep MATCHES "/diaguids[.]lib$" AND NOT EXISTS "${dep}")
        if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "ARM64")
          set(dia_arch arm64)
        elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
          set(dia_arch amd64)
        endif()
        find_library(ECC_DIAGUIDS diaguids HINTS "$ENV{VSINSTALLDIR}/DIA SDK/lib/${dia_arch}" REQUIRED)
        list(REMOVE_ITEM pdb_deps "${dep}")
        list(APPEND pdb_deps "${ECC_DIAGUIDS}")
        set_property(TARGET LLVMDebugInfoPDB PROPERTY INTERFACE_LINK_LIBRARIES "${pdb_deps}")
      endif()
    endforeach()
  endif()
  # The Windows LLVM 19 binary distribution puts an overriding allocator in
  # LLVMSupport. Qt passes allocations across DLL boundaries and uses the
  # shared CRT. Filter only this archive member in a private build-tree copy.
  if(TARGET LLVMSupport AND NOT TARGET LLVM)
    get_target_property(support_lib LLVMSupport IMPORTED_LOCATION_RELEASE)
    if(EXISTS "${support_lib}")
      execute_process(COMMAND "${CMAKE_AR}" /nologo /list "${support_lib}"
          OUTPUT_VARIABLE llvm_members COMMAND_ERROR_IS_FATAL ANY)
      string(REGEX MATCH "[^\r\n]*rpmalloc[.]c[.]obj" llvm_allocator "${llvm_members}")
      if(llvm_allocator)
        set(filtered "${CMAKE_CURRENT_BINARY_DIR}/LLVMSupportCRT.lib")
        if(NOT EXISTS "${filtered}" OR "${support_lib}" IS_NEWER_THAN "${filtered}")
          execute_process(COMMAND "${CMAKE_AR}" /nologo "/remove:${llvm_allocator}"
              "/out:${filtered}" "${support_lib}" COMMAND_ERROR_IS_FATAL ANY)
        endif()
        set_property(TARGET LLVMSupport PROPERTY IMPORTED_LOCATION_RELEASE "${filtered}")
      endif()
    endif()
  endif()
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(eproject STATIC
    src/project.cpp src/project_format.cpp src/gb.cpp src/libs/iext_rows.cpp src/dependencies.cpp src/lexer.cpp
    src/preprocessor.cpp src/syntax.cpp src/library.cpp src/wrappers.cpp src/corelib.cpp
    src/libs/pinyin.cpp src/libs/catalog.cpp src/libs/widgets.cpp src/legacy.cpp src/module_io.cpp
    src/module_interface.cpp src/forms.cpp src/iext_forms.cpp src/bytecode.cpp
)
target_link_libraries(eproject PUBLIC Qt5::Core)
target_include_directories(eproject PUBLIC src)
target_sources(eproject PRIVATE src/class_extensions.cpp src/support.cpp src/platform/catalog.cpp
    src/platform/regex_catalog.cpp src/libs/calc_catalog.cpp)
add_library(ert STATIC
    src/runtime.cpp src/foreign_runtime.cpp src/libs/items.cpp src/libs/images.cpp src/libs/imageframe.cpp
    src/libs/window.cpp src/libs/filecontrols.cpp
    src/libs/files.cpp src/libs/regex.cpp src/libs/bytes.cpp src/libs/data.cpp src/libs/calendar.cpp
    src/libs/dates.cpp src/libs/datecontrols.cpp src/libs/events.cpp src/libs/editbox.cpp
    src/libs/extra.cpp src/libs/lists.cpp
)
# Register each platform capability with its signature table and its
# implementation. Extra translation units share the same catalog.
set(ecc_platform_ports
    geometry desktop xmlrpc graphics surfaces drop capture playback office scene speech mail download
    transport wizard webform internet torrent phone wnet ui midi mixer recording processor request environment taskbar
)
foreach(port IN LISTS ecc_platform_ports)
    target_sources(eproject PRIVATE src/platform/${port}_catalog.cpp)
    target_sources(ert PRIVATE src/platform/${port}.cpp)
endforeach()
target_sources(ert PRIVATE
    src/platform/encoding.cpp src/platform/gamepad.cpp src/platform/scene_resources.cpp src/platform/scene_render.cpp
    src/platform/scene_image.cpp src/platform/scene_model.cpp src/platform/excel.cpp
    src/platform/word.cpp src/platform/powerpoint.cpp src/platform/wizard_actions.cpp
    src/platform/wizard_source.cpp src/platform/text.cpp src/libs/film.cpp src/libs/accordion.cpp
    src/libs/advancedtabs.cpp src/libs/iext2extras.cpp src/libs/richedit.cpp src/libs/extensions.cpp
    src/debug_runtime.cpp src/libs/media.cpp src/libs/picture.cpp src/libs/canvas.cpp
    src/libs/printer.cpp src/libs/drawing.cpp src/libs/fonts.cpp src/libs/profile.cpp
    src/libs/preferences.cpp src/libs/special.cpp src/libs/sprite.cpp src/libs/animation_layout.cpp
    src/libs/animation.cpp
)
target_sources(ert PRIVATE src/libs/calc.cpp src/libs/matrix.cpp src/libs/fourier.cpp src/libs/fitting.cpp
                           src/libs/calculus.cpp src/libs/special_math.cpp src/libs/desktop.cpp)
target_sources(eproject PRIVATE src/platform/interfaces_catalog.cpp)
if(WIN32)
    target_sources(ert PRIVATE src/libs/automation_win.cpp)
    target_link_libraries(ert PRIVATE shell32 ole32 oleaut32 uuid advapi32 sapi mpr winmm setupapi xinput9_1_0 gdi32 comctl32)
endif()
# Keep the SDK metadata, runtime implementation and integration test for
# each port together. The runtime alone links to toolkit-specific backends.
set(ecc_native_ports
    endpoints
    script
    datasource
    oa
    extmenu
    jedi
    vclbase
    wedb
    htmlview
    vectorframe
    codeedit
    figures
    bitmap chart commobj console edb grid iext5 iext6 imageconvert ipc
    logo mysql sqlite structures threads variants xml zip
)
foreach(port IN LISTS ecc_native_ports)
    target_sources(eproject PRIVATE src/libs/${port}_catalog.cpp)
    target_sources(ert PRIVATE src/libs/${port}.cpp)
endforeach()
target_include_directories(ert SYSTEM PRIVATE "${ECC_BOOST_INCLUDE_DIR}")
target_link_libraries(ert PRIVATE eproject Qt5::Widgets Qt5::Network Qt5::PrintSupport Qt5::Sql Qt5::Xml)
add_library(ecc_link_config INTERFACE)
# Generated programs link the runtime archive directly, so share the resolved
# dependency with the command line driver and with CMake consumers.
if(WIN32)
    find_path(ECC_WINSQLITE_INCLUDE NAMES winsqlite3.h PATH_SUFFIXES winsqlite)
    find_library(ECC_WINSQLITE_LIB NAMES winsqlite3)
endif()
if(ECC_WINSQLITE_INCLUDE AND ECC_WINSQLITE_LIB)
    target_compile_definitions(ert PRIVATE ECC_WINSQLITE=1)
    target_include_directories(ert SYSTEM PRIVATE "${ECC_WINSQLITE_INCLUDE}")
    target_link_libraries(ert PRIVATE "${ECC_WINSQLITE_LIB}")
    target_compile_definitions(ecc_link_config INTERFACE ECC_SQLITE="${ECC_WINSQLITE_LIB}")
else()
    find_package(SQLite3 REQUIRED)
    if(TARGET SQLite3::SQLite3)
        set(ecc_sqlite_target SQLite3::SQLite3)
    else()
        set(ecc_sqlite_target SQLite::SQLite3)
    endif()
    target_link_libraries(ert PRIVATE ${ecc_sqlite_target})
    target_compile_definitions(ecc_link_config INTERFACE ECC_SQLITE="$<TARGET_LINKER_FILE:${ecc_sqlite_target}>")
endif()
if(APPLE)
    enable_language(OBJCXX)
    set_property(TARGET ert PROPERTY OBJCXX_STANDARD 17)
    target_sources(ert PRIVATE src/platform/speech_mac.mm)
    set_source_files_properties(src/platform/speech_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(src/platform/recording.cpp PROPERTIES LANGUAGE OBJCXX COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(ert PRIVATE "-framework CoreFoundation" "-framework Foundation" "-framework AVFoundation" "-framework CoreMIDI" "-framework CoreAudio" objc)
elseif(NOT WIN32)
    find_package(Qt5TextToSpeech 5.15 QUIET HINTS "${Qt5_DIR}/../Qt5TextToSpeech")
    if(TARGET Qt5::TextToSpeech)
        target_link_libraries(ert PRIVATE Qt5::TextToSpeech)
        target_compile_definitions(ert PRIVATE ECC_HAS_TTS=1)
        target_compile_definitions(ecc_link_config INTERFACE ECC_QT_TTS="$<TARGET_LINKER_FILE:Qt5::TextToSpeech>")
    endif()
    find_path(ECC_ESPEAK_INCLUDE espeak-ng/speak_lib.h)
    find_library(ECC_ESPEAK_LIBRARY espeak-ng)
    if(ECC_ESPEAK_INCLUDE AND ECC_ESPEAK_LIBRARY)
        target_include_directories(ert SYSTEM PRIVATE "${ECC_ESPEAK_INCLUDE}")
        target_link_libraries(ert PRIVATE "${ECC_ESPEAK_LIBRARY}")
        target_compile_definitions(ert PRIVATE ECC_HAS_ESPEAK=1)
        target_compile_definitions(ecc_link_config INTERFACE ECC_ESPEAK="${ECC_ESPEAK_LIBRARY}")
    endif()
    find_package(ALSA QUIET)
    if(TARGET ALSA::ALSA)
        target_link_libraries(ert PRIVATE ALSA::ALSA)
        target_compile_definitions(ert PRIVATE ECC_HAS_ALSA=1)
        target_compile_definitions(ecc_link_config INTERFACE ECC_ALSA="$<TARGET_FILE:ALSA::ALSA>")
    endif()
    find_package(ICU REQUIRED COMPONENTS i18n uc)
    target_link_libraries(ert PRIVATE ICU::i18n ICU::uc)
    target_compile_definitions(ecc_link_config INTERFACE ECC_ICU_I18N="$<TARGET_LINKER_FILE:ICU::i18n>"
        ECC_ICU_CORE="$<TARGET_LINKER_FILE:ICU::uc>")
endif()
# JNI is optional. Keep headers and the loadable VM from the same JDK,
# and don't require a JVM at program startup for projects that never use it.
option(ECC_WITH_JAVA "Enable Javalib when a native JDK is installed" ON)
set(ECC_JAVA_HOME "" CACHE PATH "JDK root for the native Javalib backend")
if(ECC_WITH_JAVA)
    if(APPLE)
        set(jni_platform darwin)
        set(jvm_file lib/server/libjvm.dylib)
    elseif(WIN32)
        set(jni_platform win32)
        set(jvm_file bin/server/jvm.dll)
    else()
        set(jni_platform linux)
        set(jvm_file lib/server/libjvm.so)
    endif()
    set(jdk_roots "${ECC_JAVA_HOME}")
    if(NOT ECC_JAVA_HOME)
        find_program(ecc_javac javac)
        if(ecc_javac)
            get_filename_component(javac_path "${ecc_javac}" REALPATH)
            get_filename_component(javac_bin "${javac_path}" DIRECTORY)
            get_filename_component(javac_home "${javac_bin}" DIRECTORY)
        endif()
        list(APPEND jdk_roots "$ENV{JAVA_HOME}" "${javac_home}")
        if(APPLE)
            list(APPEND jdk_roots /opt/homebrew/opt/openjdk/libexec/openjdk.jdk/Contents/Home
                /usr/local/opt/openjdk/libexec/openjdk.jdk/Contents/Home)
        endif()
    endif()
    foreach(jdk IN LISTS jdk_roots)
        file(TO_CMAKE_PATH "${jdk}" jdk)
        if(IS_ABSOLUTE "${jdk}" AND EXISTS "${jdk}/include/jni.h"
            AND EXISTS "${jdk}/include/${jni_platform}/jni_md.h" AND EXISTS "${jdk}/${jvm_file}")
            set(ecc_jni ON)
            target_include_directories(ert SYSTEM PRIVATE "${jdk}/include" "${jdk}/include/${jni_platform}")
            target_compile_definitions(ert PRIVATE ECC_JVM_FILE="${jdk}/${jvm_file}")
            message(STATUS "Javalib uses ${jdk}/${jvm_file}")
            break()
        endif()
    endforeach()
    if(ECC_JAVA_HOME AND NOT ecc_jni)
        message(FATAL_ERROR "ECC_JAVA_HOME needs JNI headers and ${jvm_file} in the same JDK")
    endif()
endif()
# Compile and publish exactly the selected backend. Both implementations
# provide the same symbols so a source browser cannot infer this afterwards.
target_sources(eproject PRIVATE src/platform/java_catalog.cpp)
if(ecc_jni)
    target_sources(ert PRIVATE src/platform/java.cpp)
else()
    target_sources(ert PRIVATE src/platform/java_unavailable.cpp)
endif()
if(TARGET SDL2::SDL2)
    target_link_libraries(ert PRIVATE SDL2::SDL2)
    target_compile_definitions(ert PRIVATE ECC_SDL_GAMEPAD=1)
    target_compile_definitions(ecc_link_config INTERFACE ECC_PAD_LIBRARY="$<TARGET_LINKER_FILE:SDL2::SDL2>")
elseif(TARGET Qt5::Gamepad)
    target_link_libraries(ert PRIVATE Qt5::Gamepad)
    target_compile_definitions(ert PRIVATE ECC_HAS_GAMEPAD=1)
    target_compile_definitions(ecc_link_config INTERFACE ECC_PAD_LIBRARY="$<TARGET_LINKER_FILE:Qt5::Gamepad>")
endif()
if(TARGET Qt5::Multimedia)
    target_link_libraries(ert PRIVATE Qt5::Multimedia)
    target_compile_definitions(ert PRIVATE ECC_HAS_AUDIO=1)
    target_compile_definitions(ecc_link_config INTERFACE ECC_QT_MEDIA="$<TARGET_LINKER_FILE:Qt5::Multimedia>")
endif()
target_compile_definitions(ecc_link_config INTERFACE
    ECC_CXX="${CMAKE_CXX_COMPILER}"
    ECC_RT="$<TARGET_FILE_NAME:ert>"
    ECC_PROJECT="$<TARGET_FILE_NAME:eproject>"
    ECC_QT_SQL="$<TARGET_LINKER_FILE:Qt5::Sql>"
    ECC_QT_XML="$<TARGET_LINKER_FILE:Qt5::Xml>"
    ECC_QT_PRINT="$<TARGET_LINKER_FILE:Qt5::PrintSupport>"
    ECC_QT_WIDGETS="$<TARGET_LINKER_FILE:Qt5::Widgets>"
    ECC_QT_GUI="$<TARGET_LINKER_FILE:Qt5::Gui>"
    ECC_QT_NETWORK="$<TARGET_LINKER_FILE:Qt5::Network>"
    ECC_QT_CORE="$<TARGET_LINKER_FILE:Qt5::Core>")
# Build support libraries from their public Easy Language sources. This
# compiler emits an object without needing a runtime archive to link it.
set(ecc_source_ports
    BmpOperate btdownload CnCalendar cncnv commobj console DeelxRegEx downlib dp1 eAPI eCalc eCompress EDataStructure eDB EdirectX edroptarget EInterProcess eExcel2000 eImgConverter eMMedia eOALib ePPT2000 ESpeechEngine EThread EVectorAFrame ewizard
    eWord2000 EXMLParser Exmlrpc Figures iconv iext2 internet isapi Javalib mysql ogrelib OPenGL PhoneCortrol pop3 RegEx shell shellEx sock spec sqlite3 WNet
    xplib
)
list(JOIN ecc_source_ports "," ecc_support_names)
target_compile_definitions(eproject PRIVATE ECC_SUPPORT_NAMES="${ecc_support_names}"
    ECC_SUPPORT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/support")
if(ECC_HOST_ECC)
    add_executable(ecc_supportc IMPORTED)
    set_target_properties(ecc_supportc PROPERTIES IMPORTED_LOCATION "${ECC_HOST_ECC}")
    set(ecc_support_args --target "${ecc_runtime_target}")
else()
    add_library(efront STATIC
        src/compiler.cpp src/expressions.cpp src/flow.cpp src/gui.cpp src/widget_commands.cpp src/records.cpp
        src/foreign.cpp src/ports.cpp
    )
    target_include_directories(efront SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
    if(NOT MSVC)
        find_program(ECC_LLD_LINK NAMES lld-link HINTS "${LLVM_TOOLS_BINARY_DIR}")
        if(ECC_LLD_LINK)
            target_compile_definitions(efront PRIVATE ECC_LLD_LINK="${ECC_LLD_LINK}")
        endif()
    endif()
    target_sources(efront PRIVATE src/debug_ir.cpp)
    target_link_libraries(efront PUBLIC eproject PRIVATE ecc_link_config)
    set(ecc_backends)
    foreach(arch IN ITEMS X86 AArch64 ARM)
        if(arch IN_LIST LLVM_TARGETS_TO_BUILD)
            list(APPEND ecc_backends "${arch}")
            target_compile_definitions(efront PRIVATE "ECC_LLVM_${arch}")
        endif()
    endforeach()
    if(TARGET LLVM)
      target_link_libraries(efront PRIVATE LLVM)
    else()
      llvm_map_components_to_libnames(llvm_libs core support native nativecodegen target transformutils ${ecc_backends})
      target_link_libraries(efront PRIVATE ${llvm_libs})
    endif()
    add_executable(ecc_supportc src/main.cpp)
    target_link_libraries(ecc_supportc PRIVATE efront)
endif()
foreach(port IN LISTS ecc_source_ports)
    set(project_dir "${CMAKE_CURRENT_SOURCE_DIR}/support/${port}")
    set(entry "${project_dir}/${port}.eproj")
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${project_dir}/*.ecc")
    # Ship sources with the compiler and IDE so that moving the kit keeps
    # definition navigation working. Only include projects built into ert.
    foreach(input IN ITEMS "${entry}" ${sources})
        file(RELATIVE_PATH relative "${CMAKE_CURRENT_SOURCE_DIR}/support" "${input}")
        configure_file("${input}" "support/${relative}" COPYONLY)
        foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
            configure_file("${input}" "${config}/support/${relative}" COPYONLY)
        endforeach()
    endforeach()
    set(obj "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/ert.support/$<CONFIG>/${port}${CMAKE_CXX_OUTPUT_EXTENSION}")
    add_custom_command(OUTPUT "${obj}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/ert.support/$<CONFIG>"
        COMMAND "$<TARGET_FILE:ecc_supportc>" object "${entry}" "${obj}" --replace-output ${ecc_support_args}
        DEPENDS ecc_supportc "${entry}" ${sources}
        COMMENT "ECC support library ${port}" VERBATIM)
    target_sources(ert PRIVATE "${obj}")
endforeach()
if(ECC_HOST_ECC)
    include(cmake/WindowsRuntime.cmake)
    return()
endif()
# The same index and local editor protocol serve the headless compiler and
# the GUI. Keep the compiler usable without a display server.
add_library(elanguage STATIC src/completion.cpp src/native_source.cpp src/native_dispatch.cpp src/mcp_common.cpp)
target_compile_definitions(elanguage PRIVATE ECC_RUNTIME_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(elanguage PUBLIC eproject)
add_executable(ecc src/main.cpp src/mcp_server.cpp src/mcp_tools.cpp)
target_compile_definitions(ecc PRIVATE ECC_ENABLE_MCP)
target_link_libraries(ecc PRIVATE efront elanguage Qt5::Network)
add_dependencies(ecc ert)
# Consumers can point EasyLanguage_DIR at the same folder as ecc.
set(easy_config "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EasyLanguageConfig.cmake")
configure_file("${easy_config}" EasyLanguageConfig.cmake COPYONLY)
if(NOT WIN32)
  set(easy_windows "${CMAKE_CURRENT_BINARY_DIR}/EasyLanguageWindows.cmake")
  configure_file(cmake/EasyLanguageWindows.cmake.in "${easy_windows}" @ONLY)
endif()
foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
  configure_file("${easy_config}" "${config}/EasyLanguageConfig.cmake" COPYONLY)
  if(NOT WIN32)
    configure_file("${easy_windows}" "${config}/EasyLanguageWindows.cmake" COPYONLY)
  endif()
endforeach()
add_library(eclassic STATIC
    src/workbench.cpp src/dependency_dialog.cpp src/panes.cpp src/classic.cpp src/editor.cpp
    src/mcp_ide.cpp src/edit_language.cpp src/argument_rows.cpp src/edit_actions.cpp
    src/editor_settings.cpp src/search.cpp src/designer.cpp src/appearance_editor.cpp
    src/collection_editor.cpp
)
target_sources(eclassic PRIVATE
    src/debug_ui.cpp src/cmake_ui.cpp src/macro_ui.cpp src/class_ui.cpp src/shortcuts.cpp
    src/classic_fonts.qrc
)
set_property(TARGET eclassic PROPERTY AUTORCC ON)
target_compile_definitions(eclassic PRIVATE ECC_CMAKE="${CMAKE_COMMAND}")
# Ship the matching runtime source for read-only navigation. No external
# SDK, project files or generated lookup tables are needed by the viewer.
get_target_property(runtime_sources ert SOURCES)
# Cross-target navigation also needs the implementation of Windows-only
# interfaces when the IDE itself is running on macOS or Linux.
if(NOT WIN32)
    list(APPEND runtime_sources src/libs/automation_win.cpp)
endif()
# Include the inline definitions used by runtime translation units. Only
# these files may be followed by the IDE's native source browser.
file(GLOB runtime_headers CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "src/platform/*.hpp" "src/libs/*.hpp" "src/rt*.hpp")
list(APPEND runtime_sources ${runtime_headers} src/gb18030.hpp src/expressions.cpp src/flow.cpp)
set(runtime_files)
foreach(source IN LISTS runtime_sources)
    if(source MATCHES "^src/((platform/|libs/)?[^/]+[.](cpp|hpp|mm))$")
        set(relative "${CMAKE_MATCH_1}")
        list(APPEND runtime_files "${relative}")
        configure_file("${source}" "support/runtime/${relative}" COPYONLY)
        foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
            configure_file("${source}" "${config}/support/runtime/${relative}" COPYONLY)
        endforeach()
    endif()
endforeach()
list(REMOVE_DUPLICATES runtime_files)
list(JOIN runtime_files "," runtime_files)
set_property(SOURCE src/native_source.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    "ECC_RUNTIME_FILES=\"${runtime_files}\"")
target_link_libraries(eclassic PUBLIC elanguage Qt5::Widgets Qt5::Network PRIVATE ert Qt5::PrintSupport)
add_executable(eide src/ide.cpp)
target_link_libraries(eide PRIVATE eclassic)
add_dependencies(eide ecc)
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
      COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:ecc> $<TARGET_FILE:ert> $<TARGET_FILE:eproject> "${easy_config}" "${easy_windows}"
              "$<TARGET_FILE_DIR:eide_app>/"
      COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_FILE_DIR:ecc>/support"
              "$<TARGET_FILE_DIR:eide_app>/support"
      DEPENDS eide_app ecc ert VERBATIM)
endif()
include(CTest)
if(BUILD_TESTING)
  find_package(Qt5 REQUIRED COMPONENTS Test)
  add_executable(e_tests tests/core.cpp)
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
  add_executable(e_control_tests tests/controls.cpp)
  target_link_libraries(e_control_tests PRIVATE ert Qt5::Widgets)
  target_include_directories(e_control_tests PRIVATE src)
  add_test(NAME native_controls COMMAND e_control_tests)
  set_tests_properties(native_controls PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
  add_executable(e_ui_tests tests/ui.cpp)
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
  add_executable(e_mcp_tests tests/mcp.cpp)
  target_link_libraries(e_mcp_tests PRIVATE eclassic Qt5::Test)
  add_dependencies(e_mcp_tests ecc)
  add_test(NAME mcp COMMAND e_mcp_tests WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
  set_tests_properties(mcp PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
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
  if(WIN32 AND MSVC AND TARGET Qt5::QOffscreenIntegrationPlugin)
    add_test(NAME windows_install COMMAND "${CMAKE_COMMAND}"
        "-DBUILD=${CMAKE_BINARY_DIR}" "-DCONFIG=$<CONFIG>" "-DPOINTER_SIZE=${CMAKE_SIZEOF_VOID_P}"
        "-DMCP_TEST=$<TARGET_FILE:e_mcp_tests>"
        "-DUI_TEST=$<TARGET_FILE:e_ui_tests>" "-DQT_TEST=$<TARGET_FILE:Qt5::Test>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_install.cmake")
    set_tests_properties(windows_install PROPERTIES TIMEOUT 150)
  endif()
  if(EXISTS "${CMAKE_SOURCE_DIR}/installed/e")
    add_test(NAME original_files COMMAND ecc verify installed/e --disk WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    set_tests_properties(original_files PROPERTIES TIMEOUT 240)
  endif()
endif()
