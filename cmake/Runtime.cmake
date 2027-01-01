# Value operations compile without widgets or a display server. Keep them
# in the same installed archive to preserve the generated program's ABI.
add_library(ert_values OBJECT src/runtime/objects.cpp src/runtime/numbers.cpp src/runtime/strings.cpp)
target_include_directories(ert_values PRIVATE src)
target_link_libraries(ert_values PRIVATE Qt5::Core)

add_library(ert STATIC
    $<TARGET_OBJECTS:ert_values>
    src/runtime/application.cpp src/runtime/controls.cpp src/runtime/properties.cpp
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
