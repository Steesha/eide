cmake_minimum_required(VERSION 3.20)
project(SourceLibraryExample LANGUAGES CXX)
find_package(EasyLanguage CONFIG REQUIRED)

easy_add_support_library(portable_text PROJECT "可移植文本/可移植文本.eproj")
easy_add_executable(text_demo PROJECT "示例.eproj" SUPPORT_LIBRARIES portable_text)

enable_testing()
add_test(NAME utf8_lines COMMAND text_demo)
