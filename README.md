# EIDE · 跨平台易语言开发环境

> [!WARNING]
> **项目仍在测试阶段。** 迁移前请备份原文件，把转换结果写到新位置。遇到工程打不开、转换结果有差异、编译或运行报错等问题，请及时[提交 Issue](https://github.com/Steesha/eide/issues/new/choose)，附上复现步骤和最小示例。
>
> 用 `置入代码` 嵌入 x86 机器码、用 32 位整数保存指针或依赖 32 位 DLL 的旧模块，**大多只能用于 Windows x86**。即使目标选了 x86，LLVM 目前也无法编译部分置入代码。

EIDE 保留了易语言的表格式编辑器和窗口设计器，配套的 ECC 编译器基于 LLVM，支持生成**原生 x64 程序**。

## 项目特点

| 功能 | 使用方式 |
| --- | --- |
| **原生 x64 编译** | 用 `--target win64` 生成 64 位 Windows 程序。需要兼容 32 位环境时可选 `win32`。 |
| 直接查看和转换 | 把 `.e`、`.ec` 或 `.eproj` 拖进 IDE 查看源码。`.e` 和 `.ec` 可以互转，也能展开为可编辑的文本工程。 |
| Git 版本管理 | `.eproj` 和 `.ecc` 都是 UTF-8 纯文本，分别保存工程设置和源码。窗口和资源单独存放，代码改动可逐行比较、审查和合并。 |
| 跨平台开发 | 在 Windows、macOS、Linux 上使用 IDE 和命令行。用条件编译隔离平台相关实现，用 CMake 组合应用、模块和源码支持库。 |
| 交叉编译 | 配好目标工具链后，可以在 macOS 或 Linux 上生成 Windows x64 或 x86 可执行文件。 |

## 从旧模块迁移到 x64

推荐通过 [MCP](docs/MCP.md) 让 AI 智能体先找出程序实际调用的命令，再用纯 ECC 逐项重写和测试，逐步去掉对精易模块等大型旧模块的依赖。需要在多个程序间复用时，也可以保留公开接口，把精易模块或其他模块本身重构成纯 ECC 工程，直接引用它的 `.eproj`。

迁移模块时，请检查整个模块工程，覆盖当前程序没有调用的子程序。用 `targets` 查看依赖限制，用 `--keep-going` 一次收集多个子程序的错误。

```sh
ecc targets 模块.eproj
ecc check 模块.eproj --target win64 --keep-going
```

把工程转成文本后，原有的机器码、指针宽度和 DLL 依赖仍需逐项处理。建议在 x86 和 x64 上用相同输入核对结果。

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

要生成 Windows x64 程序，先准备[目标运行库和链接工具](docs/build.md#在其他系统生成-windows-程序)，再执行以下命令。只检查源码时可单独运行第一条。

```sh
ecc check 问候.eproj --target win64
ecc build 问候.eproj 问候.exe --target win64
```

执行 `ecc help` 查看全部命令。想了解单个命令的选项，用 `ecc help check`、`ecc help mcp` 等。

## 查看和转换文件

例如，手上只有一个 `工具.ec` 时，可以直接查看源码，导出为 `.e`，再将模块源码发布为 `.ec`。

```sh
ecc source 工具.ec
ecc export 工具.ec 还原.e
ecc export 还原.e 重新发布.ec
```

要长期维护，可以在 IDE 中另存为工程，也可以用 `import` 导入 `.e` 或 `.ec`。每个工程使用独立目录，把工程文件、源码、窗口、资源和依赖声明一起提交到 Git。

```sh
ecc import 工具.ec 迁移/工具.eproj
ecc check 迁移/工具.eproj --target legacy
ecc export 迁移/工具.eproj 模块.e
ecc build 迁移/工具.eproj 模块.ec
```

`legacy` 检查 Windows x86 格式的生成和回读。导出时会展开对应的条件分支，其他平台的源码仍保留在工程中。`.ec` 发布时已删除的私有名称和注释无法恢复。用 `ecc verify 工具.ec --disk` 可以逐字节检查未编辑文件的往返结果。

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

## 反馈与贡献

请按 [Issue 规范](CONTRIBUTING.md#提交-issue)提供版本、系统、目标架构和复现步骤。[提交 PR](CONTRIBUTING.md#提交-pr) 时请说明改动和验证结果。C、C++ 和 Objective-C 系列代码统一使用 clang-format 23.1.8 和仓库里的 `.clang-format`，首次贡献请[启用提交检查](CONTRIBUTING.md#统一格式)。

## 许可证

项目代码采用 [MIT 许可证](LICENSE)。随附的 ECC Screen 12 字体单独采用 [SIL Open Font License 1.1](src/fonts/OFL.txt)。
