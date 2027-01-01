cmake_minimum_required(VERSION 3.20)
project(ECC LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(cmake/Dependencies.cmake)

# The compiler, the editor and generated programs share this archive. Keep
# it independent of LLVM, the display server and any client protocol.
add_library(eproject STATIC
    src/storage.cpp src/project.cpp src/project_format.cpp src/target.cpp src/gb.cpp
    src/lexer.cpp src/preprocessor.cpp src/syntax.cpp src/class_extensions.cpp
    src/dependencies.cpp src/dependencies/resolution.cpp src/dependencies/lookup.cpp
    src/dependencies/usage.cpp src/dependencies/native.cpp src/dependencies/edit.cpp
    src/dependencies/legacy.cpp src/dependencies/link.cpp
    src/library.cpp src/wrappers.cpp src/corelib.cpp src/core/commands.cpp src/support.cpp
    src/libs/pinyin.cpp src/libs/catalog.cpp src/libs/widgets.cpp src/libs/iext_rows.cpp
    src/libs/calc_catalog.cpp src/platform/catalog.cpp src/platform/regex_catalog.cpp
    src/legacy.cpp src/module_io.cpp src/module_interface.cpp src/forms.cpp
    src/iext_forms.cpp src/bytecode.cpp
)
target_link_libraries(eproject PUBLIC Qt5::Core)
target_include_directories(eproject PUBLIC src)
include(cmake/Runtime.cmake)

# Compiling the bundled libraries only needs the object emitter. Do not
# create a cycle by requiring a completed runtime to run the bootstrap tool.
if(ECC_HOST_ECC)
    add_executable(ecc_supportc IMPORTED)
    set_target_properties(ecc_supportc PROPERTIES IMPORTED_LOCATION "${ECC_HOST_ECC}")
    set(ecc_support_args --target "${ecc_runtime_target}")
else()
    include(cmake/Compiler.cmake)
    add_executable(ecc_supportc src/main.cpp)
    target_link_libraries(ecc_supportc PRIVATE edriver)
endif()
include(cmake/SourceLibraries.cmake)
if(ECC_HOST_ECC)
    include(cmake/WindowsRuntime.cmake)
    return()
endif()

add_library(elanguage STATIC
    src/completion.cpp src/completion/symbols.cpp src/completion/context.cpp
    src/completion/scope.cpp src/completion/query.cpp
    src/editor_settings.cpp src/native_source.cpp src/native_dispatch.cpp)
target_compile_definitions(elanguage PRIVATE ECC_RUNTIME_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(elanguage PUBLIC eproject)

add_library(emcp_common STATIC src/mcp_common.cpp src/mcp/client_config.cpp)
target_link_libraries(emcp_common PUBLIC eproject)
add_library(emcp_server STATIC src/mcp_server.cpp src/mcp_tools.cpp
    src/mcp/protocol.cpp src/mcp/calls.cpp src/mcp/http.cpp src/mcp/http_request.cpp)
target_link_libraries(emcp_server PUBLIC emcp_common PRIVATE efront elanguage Qt5::Network)

add_executable(ecc src/main.cpp)
target_compile_definitions(ecc PRIVATE ECC_ENABLE_MCP)
target_link_libraries(ecc PRIVATE edriver emcp_server)
add_dependencies(ecc ert)

add_library(eeditor STATIC
    src/classic.cpp src/editor.cpp src/edit_language.cpp src/argument_rows.cpp src/edit_actions.cpp
    src/classic_fonts.qrc
    src/editor/rows.cpp
    src/editor/scopes.cpp
    src/editor/highlight.cpp
    src/editor/layout.cpp
    src/editor/geometry.cpp
    src/editor/fields.cpp
    src/editor/paint.cpp
    src/editor/mouse.cpp
    src/editor/input.cpp
    src/editor/completion.cpp
    src/editor/lines.cpp
    src/editor/keys.cpp
    src/editor/projection.cpp
    src/editor/sheet.cpp
    src/editor/markers.cpp
    src/editor/navigation.cpp
)
set_property(TARGET eeditor PROPERTY AUTORCC ON)
target_link_libraries(eeditor PUBLIC elanguage Qt5::Widgets)

add_library(eclassic STATIC
    src/workbench.cpp src/workbench/actions.cpp src/workbench/project.cpp
    src/workbench/libraries.cpp src/workbench/navigation.cpp src/workbench/build.cpp
    src/dependency_dialog.cpp src/panes.cpp
    src/settings_dialog.cpp src/mcp_ide.cpp src/mcp/sharing.cpp src/mcp/dialog.cpp src/mcp_help.qrc
    src/search.cpp src/designer.cpp src/appearance_editor.cpp
    src/collection_editor.cpp
)
set_property(TARGET eclassic PROPERTY AUTORCC ON)
target_sources(eclassic PRIVATE
    src/debug_ui.cpp src/cmake_ui.cpp src/macro_ui.cpp src/class_ui.cpp src/shortcuts.cpp
)
target_compile_definitions(eclassic PRIVATE ECC_CMAKE="${CMAKE_COMMAND}")
target_link_libraries(eclassic PUBLIC eeditor emcp_common Qt5::Widgets Qt5::Network PRIVATE ert Qt5::PrintSupport)
add_executable(eide src/ide.cpp)
target_link_libraries(eide PRIVATE eclassic)
add_dependencies(eide ecc)

include(cmake/Package.cmake)
include(CTest)
if(BUILD_TESTING)
    include(cmake/Tests.cmake)
endif()
