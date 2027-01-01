# 构建与交叉编译

## 在现有工程里使用 ECC

给应用生成 CMake 工程时，在包含 `问候.eproj` 的目录执行以下命令。把 `EasyLanguage_DIR` 换成工具链所在目录。已有构建脚本会被保留。

```sh
ecc cmake 问候.eproj
cmake -S . -B build -G Ninja -DEasyLanguage_DIR="/opt/ecc" -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target app
```

## 加入现有的 CMake 项目

给应用和模块各建一个工程目录，避免覆盖同名的源码、资源或支持库。以下示例从另一个空目录开始。

```sh
ecc new 问候/问候.eproj --console
ecc new 运算/运算.eproj --module
```

把下面的内容保存为 `CMakeLists.txt`。应用和模块按相同目标架构编译，模块无需先发布成 `.ec`。

```cmake
cmake_minimum_required(VERSION 3.20)
project(Hello LANGUAGES CXX)
find_package(EasyLanguage CONFIG REQUIRED)
easy_add_source_module(math_module PROJECT "运算/运算.eproj")
easy_add_executable(app PROJECT "问候/问候.eproj" MODULES math_module)
```

按上面的 `cmake -S` 和 `cmake --build` 命令构建。模块可以改在子工程中声明，再用 `add_subdirectory` 引入。源码支持库用 `easy_add_support_library` 声明，传给应用的 `SUPPORT_LIBRARIES`。已经写入工程的依赖可以由工具链自动发现。

## 准备开发环境

在 Debian 13 上可以用以下命令安装开发包、音视频组件和中文字体。

```sh
sudo apt-get update
sudo apt-get install --no-install-recommends g++ cmake ninja-build llvm-dev \
  qtbase5-dev qtmultimedia5-dev libqt5sql5-sqlite libgl-dev libasound2-dev \
  libicu-dev libboost-dev libsqlite3-dev fonts-wqy-zenhei
```

接着按[从源码构建](../README.md#从源码构建)编译。没有图形桌面时，可用 `QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure` 运行测试。

macOS 上，安装 Xcode 命令行工具后，可以用 Homebrew 安装其余依赖。

```sh
brew install cmake ninja llvm qt@5 boost sqlite
```

构建后打开 `build/易语言.app`。开发构建仍依赖本机 Qt 和 LLVM。

## 在 Windows 上构建和安装

请使用与 Qt 架构匹配的 Visual Studio 开发者 PowerShell，并安装 Windows SDK。把 `QT_DIR` 设为对应版本的 Qt 安装目录，`LLVM_DIR` 设为 LLVM 的 CMake 配置目录。多套编译器共存时，显式选择 MSVC。

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl "-DCMAKE_PREFIX_PATH=$env:QT_DIR" "-DLLVM_DIR=$env:LLVM_DIR"
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
$kit = Join-Path $env:LOCALAPPDATA 'Programs\EasyLanguageIDE'
cmake --install build --config Release --prefix $kit
Start-Process (Join-Path $kit 'eide.exe')
```

编译器需要匹配的本机链接工具和系统 SDK。运行生成的图形程序还需要 Qt 动态库与平台插件。分发给未安装工具链的用户时，请在干净的目标系统上试运行。

Qt Multimedia 可启用音视频功能。若要使用 Java 支持库，配置时传入 `-DECC_JAVA_HOME=本机JDK目录` 并使用相同架构的 JDK。不需要时可传 `-DECC_WITH_JAVA=OFF`。Boost 不在默认搜索路径时可通过 `ECC_BOOST_INCLUDE_DIR` 指定包含 boost 的目录。

## 在其他系统生成 Windows 程序

先判断需要验证到哪一步。LLVM 含有相应后端时，可以先检查源码和生成目标文件。链接可执行程序还需要目标架构的运行库、Qt 导入库、MSVC 和 Windows SDK 链接库。

```sh
ecc check 问候.eproj --target win32 --keep-going
ecc object 问候.eproj 问候.obj --target win32
ecc build 问候.eproj 问候.exe --target win32
```

准备 x86 运行库时，在 Windows 的 x86 开发者命令提示符中，将 `ECC_KIT` 设为可运行的宿主工具链目录，`QT32` 设为 32 位 MSVC 版 Qt 的安装位置。在 ECC 源码根目录执行以下命令。

```bat
cmake -S . -B build-x86 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl "-DCMAKE_PREFIX_PATH=%QT32%" "-DECC_HOST_ECC=%ECC_KIT%/ecc.exe"
cmake --build build-x86
cmake --install build-x86 --prefix "%ECC_KIT%/targets/Windows-x86"
```

准备 x64 运行库时，在 x64 开发者命令提示符中指定 64 位 Qt 安装位置 `QT64`，使用独立的构建目录。

```bat
cmake -S . -B build-x64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl "-DCMAKE_PREFIX_PATH=%QT64%" "-DECC_HOST_ECC=%ECC_KIT%/ecc.exe"
cmake --build build-x64
cmake --install build-x64 --prefix "%ECC_KIT%/targets/Windows-x86_64"
```

即使编译器本身运行在 Windows x64，也要单独构建交叉编译用的 x64 运行库。LLVM 可能要求编译器使用静态 C 运行库，目标程序和 Qt 则使用动态 C 运行库。指定 `ECC_HOST_ECC` 后，CMake 会按目标程序的要求构建。

在宿主系统设置 `ECC_TARGETS_DIR` 指向这些目标的共同父目录。macOS 或 Linux 还需提供 `lld-link`，用 `ECC_WINDOWS_LIB` 指定目标架构的 MSVC、UCRT 和 Windows SDK 库目录，多个目录按宿主路径分隔符连接。用 CMake 跨平台构建时还要准备 `clang-cl`、`llvm-lib`、`llvm-rc` 和 `llvm-mt`，配置时传入配套的 `EasyLanguageWindows.cmake` 作为 `CMAKE_TOOLCHAIN_FILE`，用 `EasyLanguage_TARGET` 选择 `win32` 或 `win64`。

切换架构时使用不同的构建目录。可用 `ecc toolchain --target win32 --json` 核对实际选中的运行库、链接器和库目录。
