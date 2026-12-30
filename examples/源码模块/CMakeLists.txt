cmake_minimum_required(VERSION 3.20)
project(SourceModuleExample LANGUAGES CXX)
find_package(EasyLanguage CONFIG REQUIRED)

add_subdirectory("时长")
easy_add_executable(app PROJECT "示例.eproj" MODULES duration)

enable_testing()
add_test(NAME duration_conversion COMMAND app)
