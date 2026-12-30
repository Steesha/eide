cmake_minimum_required(VERSION 3.20)
project(JingYiStartup LANGUAGES CXX)
find_package(EasyLanguage CONFIG REQUIRED)
add_subdirectory("模块")
easy_add_executable(startup_test PROJECT "自检.eproj" MODULES startup)
add_dependencies(startup_test startup)

if(CMAKE_HOST_WIN32 AND WIN32)
  enable_testing()
  get_target_property(runtime EasyLanguage::Runtime EASY_RUNTIME_DIR)
  add_test(NAME startup_test COMMAND "${CMAKE_COMMAND}" -E env
    "PATH=${runtime};$ENV{PATH}" "QT_PLUGIN_PATH=${runtime}" "$<TARGET_FILE:startup_test>")
endif()
