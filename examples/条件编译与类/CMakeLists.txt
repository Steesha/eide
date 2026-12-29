cmake_minimum_required(VERSION 3.20)
project(Greeting LANGUAGES CXX)
find_package(EasyLanguage CONFIG REQUIRED)

option(SHOW_INDEX "显示问候序号" ON)
easy_add_executable(greeting PROJECT "条件编译与类.eproj" OUTPUT_NAME "平台问候")
target_compile_definitions(greeting PRIVATE "显示序号=$<BOOL:${SHOW_INDEX}>")

enable_testing()
add_test(NAME greeting_output COMMAND greeting)
set_tests_properties(greeting_output PROPERTIES PASS_REGULAR_EXPRESSION "问候结束")
