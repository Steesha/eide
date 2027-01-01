# Build support libraries from their public Easy Language sources. This
# compiler emits an object without needing a runtime archive to link it.
function(ecc_stage_source input relative)
    configure_file("${input}" "support/${relative}" COPYONLY)
    foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
        configure_file("${input}" "${config}/support/${relative}" COPYONLY)
    endforeach()
    # Packaging must use the same set as source navigation. An incremental
    # build directory may also contain files from older library versions.
    set_property(TARGET ert APPEND PROPERTY ECC_SUPPORT_FILES "${relative}")
endfunction()

set(ecc_source_ports
    BmpOperate btdownload CnCalendar cncnv commobj console DeelxRegEx downlib dp1 eAPI eCalc
    eCompress EDataStructure eDB EdirectX edroptarget EInterProcess eExcel2000 eImgConverter
    eMMedia eOALib ePPT2000 ESpeechEngine EThread EVectorAFrame ewizard eWord2000 EXMLParser
    Exmlrpc Figures iconv iext2 internet isapi Javalib mysql ogrelib OPenGL PhoneCortrol pop3
    RegEx shell shellEx sock spec sqlite3 WNet xplib
)
list(JOIN ecc_source_ports "," ecc_support_names)
target_compile_definitions(eproject PRIVATE ECC_SUPPORT_NAMES="${ecc_support_names}"
    ECC_SUPPORT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/support")

foreach(port IN LISTS ecc_source_ports)
    set(project_dir "${CMAKE_CURRENT_SOURCE_DIR}/support/${port}")
    set(entry "${project_dir}/${port}.eproj")
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${project_dir}/*.ecc")
    # Ship sources with the compiler and IDE so that moving the kit keeps
    # definition navigation working. Only include projects built into ert.
    foreach(input IN ITEMS "${entry}" ${sources})
        file(RELATIVE_PATH relative "${CMAKE_CURRENT_SOURCE_DIR}/support" "${input}")
        ecc_stage_source("${input}" "${relative}")
    endforeach()
    set(obj "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/ert.support/$<CONFIG>/${port}${CMAKE_CXX_OUTPUT_EXTENSION}")
    add_custom_command(OUTPUT "${obj}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/ert.support/$<CONFIG>"
        COMMAND "$<TARGET_FILE:ecc_supportc>" object "${entry}" "${obj}" --replace-output ${ecc_support_args}
        DEPENDS ecc_supportc "${entry}" ${sources}
        COMMENT "ECC support library ${port}" VERBATIM)
    target_sources(ert PRIVATE "${obj}")
endforeach()
