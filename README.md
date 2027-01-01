# 易语言 · ECC

ECC 让你用中文写程序、用 Git 审查修改，并用 LLVM 为不同平台生成本机代码。桌面 IDE 提供表格式编辑、窗口设计和调试，命令行适合自动构建。两者可以打开同一个工程。

## 第一次运行

拿到完整安装包后，在 Windows 双击 `eide.exe`，在 macOS 打开“易语言”，在 Linux 运行 `eide`。移动安装位置时请保留整套工具链。

1. 选择“程序 → 新建程序”，创建控制台工程。已有工程可以直接拖进窗口。
2. 在启动子程序的 `返回 (0)` 前加一行 `调试输出 (“你好，易语言”)`。
3. 按 F5 运行，在输出窗口查看结果。按 F7 编译，按 Ctrl+Shift+W 关闭项目。

习惯终端的话，将工具链加入 PATH，在一个空目录里执行下面三条命令。新工程默认返回 0，没有输出。

```sh
ecc new 问候.eproj --console
ecc check 问候.eproj
ecc run 问候.eproj
```

执行 `ecc help` 查看全部命令。想了解单个命令的选项，用 `ecc help check`、`ecc help mcp` 等。

## 管理工程

`.eproj` 是 UTF-8 分段文本，记录编译设置和文件引用。`.ecc` 是可以逐行比较的源码。把工程、源码、窗口、资源和依赖声明一起提交，构建产物留在本地。

打开 `.e` 或 `.ec` 后可另存为工程。需要批量转换时使用以下命令。建议先保留输入文件，并把导出结果写到新文件。

```sh
ecc import 示例.e 示例.eproj
ecc targets 示例.eproj
ecc check 示例.eproj --target legacy
ecc export 示例.eproj 导出.e
```

`legacy` 会按 Windows x86 的条件分支生成并回读文件。导出会展开条件编译，其他平台分支仍保留在源工程中。已从模块中删除的私有名称和注释无法从 `.ec` 恢复。

## 接入 AI 助手

在“工具 → MCP 连接”选择客户端后复制配置。需要一个地址时，选择“本机 HTTP 地址（只读）”并点“开启并复制地址”。没有打开工程时，从“帮助 → MCP 使用说明”查看离线指南。

只用终端也可以在工程目录执行 `ecc mcp config vscode --root .`。把 `vscode` 换成 `claude`、`cursor`、`gemini`、`codex`、`codex-cli` 或 `json` 即可生成相应配置或注册命令。

## 常用任务

- [编辑、引用模块和编写跨平台代码](docs/guide.md)
- [接入 MCP，让 AI 助手读取或检查工程](docs/MCP.md)
- [使用 CMake 构建应用和准备交叉编译环境](docs/build.md)
- [参与开发和提交代码](CONTRIBUTING.md)

## 从源码构建

准备 C++17 编译器、CMake 3.20 以上、Ninja、LLVM 开发包、Boost 头文件、SQLite 和 Qt 5.15。Qt 需要 Widgets、Network、PrintSupport、Sql、Xml，运行测试还需要 Test。Linux 另需 ICU，Windows 可使用 SDK 提供的 SQLite。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

构建结束后运行 `build/eide`，Windows 上运行 `build\eide.exe`。如果 CMake 找不到依赖，用 `CMAKE_PREFIX_PATH` 指定 Qt，用 `LLVM_DIR` 指定包含 LLVM CMake 配置的目录。安装与目标运行库的准备见[构建指南](docs/build.md)。

提交 C、C++ 或 Objective-C 系列代码前，统一使用 clang-format 23.1.8 和仓库里的 `.clang-format`。执行 `python3 tools/format.py` 检查格式，首次贡献请[启用提交检查](CONTRIBUTING.md#统一格式)。
