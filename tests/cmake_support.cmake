cmake_minimum_required(VERSION 3.20)
if(NOT KIT OR NOT GENERATOR)
  message(FATAL_ERROR "Pass -DKIT=<directory containing ecc> and -DGENERATOR=<CMake generator>")
endif()
get_filename_component(KIT "${KIT}" ABSOLUTE)
string(RANDOM LENGTH 10 ALPHABET "0123456789abcdef" nonce)
set(root "${CMAKE_CURRENT_BINARY_DIR}/support-${nonce}")
if(EXISTS "${root}")
  message(FATAL_ERROR "Temporary support-library directory already exists")
endif()
set(source "${root}/工程 空格")
set(build "${root}/out")
set(products "${build}/products/Release")
file(MAKE_DIRECTORY "${source}/基础 包" "${source}/自动 包" "${source}/程序")

function(fail reason)
  file(REMOVE_RECURSE "${root}")
  message(FATAL_ERROR "${reason}")
endfunction()
function(run output success)
  execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${root}"
    RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_VARIABLE errors
    OUTPUT_STRIP_TRAILING_WHITESPACE ENCODING UTF-8 TIMEOUT 90)
  if(NOT status MATCHES "^[0-9]+$" OR (success AND NOT status EQUAL 0) OR (NOT success AND status EQUAL 0))
    fail("${ARGN} returned ${status}\n${text}\n${errors}")
  endif()
  if(NOT success)
    string(APPEND text "\n${errors}")
  endif()
  set(${output} "${text}" PARENT_SCOPE)
endfunction()
function(make target)
  run(log TRUE "${CMAKE_COMMAND}" --build "${build}" --config Release --target "${target}")
endfunction()
function(expect target expected)
  make("${target}")
  set(program "${products}/${target}")
  if(WIN32)
    string(APPEND program ".exe")
  endif()
  run(actual TRUE "${program}")
  if(NOT actual STREQUAL expected)
    fail("${target} produced '${actual}', expected '${expected}'")
  endif()
endfunction()

file(WRITE "${source}/基础 包/基础 库.eproj" [=[
{"格式":"易工程","版本":1,"类型":"支持库","名称":"basic","源码":["整数 运算.ecc"]}
]=])
set(base "${source}/基础 包/整数 运算.ecc")
file(WRITE "${base}" [=[
.版本 2
#ifndef BASE_VALUE
#define BASE_VALUE 5
#endif
.程序集 基础计算
.子程序 取基础值, 整数型, 公开
返回 (BASE_VALUE ＋ 0)
]=])
file(WRITE "${source}/上层.eproj" [=[
{"格式":"易工程","版本":1,"类型":"支持库","名称":"math","源码":["上层.ecc"]}
]=])
file(WRITE "${source}/上层.ecc" [=[
.版本 2
.程序集 计算
.子程序 累加数值, 整数型, 公开
.参数 追加, 整数型
返回 (取基础值 () ＋ 追加)
]=])
file(WRITE "${source}/自动 包/组合.eproj" [=[
{"格式":"易工程","版本":1,"类型":"支持库","名称":"combo","源码":["计算.ecc"],
 "源码支持库":["../基础 包/基础 库.eproj"]}
]=])
file(WRITE "${source}/自动 包/计算.ecc" [=[
.版本 2
.程序集 组合
.子程序 取组合值, 整数型, 公开
返回 (取基础值 () ＋ 3)
]=])
file(WRITE "${source}/程序/手工.eproj" [=[
{"格式":"易工程","版本":1,"类型":"程序","名称":"手工","源码":["手工.ecc"]}
]=])
file(WRITE "${source}/程序/手工.ecc" [=[
.版本 2
.程序集 主程序
.子程序 _启动子程序, 整数型
标准输出 (, 到文本 (累加数值 (2)))
返回 (0)
]=])
set(auto "${source}/程序/自动.eproj")
file(WRITE "${auto}" [=[
{"格式":"易工程","版本":1,"类型":"程序","名称":"自动","源码":["自动.ecc"],
 "源码支持库":["../自动 包/组合.eproj","../基础 包/基础 库.eproj"]}
]=])
file(WRITE "${source}/程序/自动.ecc" [=[
.版本 2
.程序集 主程序
.子程序 _启动子程序, 整数型
标准输出 (, 到文本 (取组合值 () ＋ 取基础值 ()))
返回 (0)
]=])
file(READ "${auto}" original)
file(WRITE "${source}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.20)
project(SourceLibrary LANGUAGES CXX)
find_package(EasyLanguage CONFIG REQUIRED)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/products/$<CONFIG>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/products/$<CONFIG>")
easy_add_support_library(base PROJECT "基础 包/基础 库.eproj" OUTPUT_NAME "基础 库" DEFINITIONS BASE_VALUE=39)
add_library(Math::Base ALIAS base)
easy_add_support_library(upper PROJECT 上层.eproj SUPPORT_LIBRARIES Math::Base base)
easy_add_executable(manual PROJECT 程序/手工.eproj SUPPORT_LIBRARIES upper upper)
easy_add_executable(automatic PROJECT 程序/自动.eproj)
easy_add_executable(mixed PROJECT 程序/自动.eproj SUPPORT_LIBRARIES base)
get_target_property(explicit upper EASY_SUPPORT_LIBRARIES)
get_target_property(deps automatic EASY_SUPPORT_LIBRARIES)
get_target_property(combined mixed EASY_SUPPORT_LIBRARIES)
list(SORT deps)
list(SORT combined)
list(LENGTH deps count)
if(NOT explicit STREQUAL "base" OR NOT count EQUAL 2 OR NOT deps STREQUAL combined)
  message(FATAL_ERROR "Wrong direct dependencies: ${explicit} | ${deps} | ${combined}")
endif()
foreach(lib IN ITEMS upper ${deps})
  get_target_property(type "${lib}" TYPE)
  if(NOT type STREQUAL "STATIC_LIBRARY" OR NOT TARGET "${lib}_ecc_check" OR TARGET "${lib}_ecc_path")
    message(FATAL_ERROR "Invalid support library target: ${lib}")
  endif()
endforeach()
if(TEST_BAD_TARGET)
  easy_add_executable(bad PROJECT 程序/手工.eproj SUPPORT_LIBRARIES manual)
endif()
]=])

set(configure "${CMAKE_COMMAND}" -S "${source}" -B "${build}" -G "${GENERATOR}"
  "-DEasyLanguage_DIR=${KIT}" -DCMAKE_BUILD_TYPE=Release)
if(PLATFORM)
  list(APPEND configure -A "${PLATFORM}")
endif()
run(log TRUE ${configure})
make(manual_ecc_check)
make(automatic_ecc_check)
file(GLOB linked "${products}/*")
if(linked)
  fail("Checking unexpectedly linked these targets: ${linked}")
endif()
expect(manual 41)
expect(automatic 81)
expect(mixed 81)
file(GLOB archives "${products}/*基础 库.*")
if(NOT archives)
  fail("Missing static library with custom OUTPUT_NAME")
endif()
file(READ "${base}" text)
string(REPLACE "＋ 0" "＋ 2" text "${text}")
file(WRITE "${base}" "${text}")
expect(manual 43)
expect(automatic 85)
file(READ "${auto}" after)
if(NOT original STREQUAL after)
  fail("The source-library build modified the consuming project")
endif()
run(log FALSE ${configure} -DTEST_BAD_TARGET=ON)
if(NOT log MATCHES "not an EasyLanguage support library target")
  fail("Expected an invalid target diagnostic, got ${log}")
endif()
file(WRITE "${source}/基础 包/基础 库.eproj" [=[
{"格式":"易工程","版本":1,"类型":"支持库","名称":"basic","源码":["整数 运算.ecc"],
 "源码支持库":["../自动 包/组合.eproj"]}
]=])
run(log FALSE ${configure} -DTEST_BAD_TARGET=OFF)
if(NOT log MATCHES "Circular EasyLanguage|循环引用")
  fail("Expected a circular support dependency diagnostic, got ${log}")
endif()

# Exercise the checked-in example with the real runtime and platform API.
# A successful CTest run means the program checked the exact UTF-8 byte
# count and all three incoming line-ending styles.
set(example "${CMAKE_CURRENT_LIST_DIR}/../examples/源码支持库")
set(build "${root}/text")
set(configure "${CMAKE_COMMAND}" -S "${example}" -B "${build}" -G "${GENERATOR}"
  "-DEasyLanguage_DIR=${KIT}" -DCMAKE_BUILD_TYPE=Release)
if(PLATFORM)
  list(APPEND configure -A "${PLATFORM}")
endif()
run(log TRUE ${configure})
make(portable_text_ecc_check)
make(text_demo_ecc_check)
make(text_demo)
run(log TRUE "${CMAKE_CTEST_COMMAND}" --test-dir "${build}" -C Release --output-on-failure --no-tests=error)
file(REMOVE_RECURSE "${root}")
message(STATUS "EasyLanguage static support library targets and dependency checks passed")
