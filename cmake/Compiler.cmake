add_library(elinker STATIC src/linker.cpp)
target_link_libraries(elinker PUBLIC eproject PRIVATE ecc_link_config)
set(ecc_builtin_sources
    src/ir/builtins.cpp src/ir/builtin_values.cpp src/ir/builtin_text.cpp
    src/ir/builtin_io.cpp src/ir/builtin_system.cpp src/ir/builtin_desktop.cpp)
add_library(efront STATIC
    ${ecc_builtin_sources}
    src/ir/values.cpp src/ir/declarations.cpp src/ir/calls.cpp
    src/ir/procedures.cpp src/ir/entry.cpp src/ir/generation.cpp
    src/compiler.cpp src/expressions.cpp src/flow.cpp src/gui.cpp src/widget_commands.cpp src/records.cpp
    src/foreign.cpp src/ports.cpp src/debug_ir.cpp
)
target_include_directories(efront SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
if(NOT MSVC)
    find_program(ECC_LLD_LINK NAMES lld-link HINTS "${LLVM_TOOLS_BINARY_DIR}")
    if(ECC_LLD_LINK)
        target_compile_definitions(elinker PRIVATE ECC_LLD_LINK="${ECC_LLD_LINK}")
    endif()
endif()
target_link_libraries(efront PUBLIC eproject elinker)
if(TARGET Qt5::Multimedia)
    target_compile_definitions(efront PRIVATE ECC_HAS_AUDIO=1)
endif()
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
add_library(edriver STATIC
    src/cli/commands.cpp src/cli/options.cpp src/cli/driver.cpp
    src/cli/catalog.cpp src/cli/project.cpp src/cli/compile.cpp)
target_link_libraries(edriver PUBLIC efront)
