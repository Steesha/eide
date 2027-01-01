# 参与开发

## 提交 Issue

先[搜索已有问题](https://github.com/Steesha/eide/issues?q=is%3Aissue)。有相同问题时，在原帖补充新的复现条件。没有找到时，请[新建 Issue](https://github.com/Steesha/eide/issues/new/choose)，每条只讨论一个问题。

**报告缺陷**时，标题写清触发条件和现象，例如「导入带资源的 .ec 后，窗口图片丢失」。正文请包含以下信息。

1. 使用的版本或提交号、运行 IDE 或编译器的系统和架构，以及编译目标。例如在 macOS arm64 上编译 Windows x64。
2. 从空工程开始的复现步骤或能独立运行的最小示例。涉及模块或支持库时，注明依赖版本。
3. 预期结果和实际结果。编译问题请贴出完整命令和首条错误，界面问题请附截图和显示缩放比例。

文件转换问题请写清转换方向和哪一步开始出现差异。可以附上 `ecc verify 文件名.ec --disk` 的输出。分享工程前请确认有权公开，删去无关业务代码和访问凭据。

**提出功能建议**时，先描述想完成的任务和当前遇到的限制，再举一个期望的操作或输入输出示例。涉及语法和格式变更时，请说明已有工程应如何处理。

## 提交 PR

- 从最新的 `main` 创建分支。一个 PR 解决一个问题，标题概括改动效果。如果有关联 Issue，在正文中引用编号。
- 说明改动原因、用户能观察到的变化和兼容性影响。界面调整附前后截图，格式变更附最小转换示例。
- 修复缺陷时补上能复现问题的测试。列出实际执行的命令、结果和未覆盖的平台。区分通过源码检查、成功链接和在目标系统运行。
- 提交前完成下方的格式检查和相关测试。让格式整理、结构调整和功能变更各自形成独立提交，避免混入无关改动和构建产物。

## 统一格式

C、C++ 和 Objective-C 系列代码统一使用 clang-format 23.1.8。编辑器选择按项目的 `.clang-format` 排版即可。首次参与时，在仓库根目录执行以下命令。

```sh
python3 -m pip install clang-format==23.1.8
git config --local core.hooksPath .githooks
```

安装过同一版本时可跳过第一条。如果本机已有 Git 钩子，保留现有设置，在提交前调用 `python3 tools/format.py --staged`。Windows 上可以把 `python3` 换成 `python`。

```sh
python3 tools/format.py --fix
python3 tools/format.py
```

第一条会改写工作区中未被 Git 忽略的源文件，包含尚未跟踪的新文件。第二条只检查。可用环境变量 `CLANG_FORMAT` 指定工具的完整路径。

提交钩子只检查暂存内容，不会自动改动或重新暂存文件。只提交部分改动时，先确认 `git diff --cached` 中的内容。修改 `.clang-format` 时，请暂存完整规则，钩子会按新规则检查全部已跟踪的源文件。

每次克隆都需要启用一次本地钩子。GitHub Actions 在推送和拉取请求时执行全量检查。仓库维护者应把 `clang-format` 设为受保护分支的必需检查，避免跳过本地钩子的提交直接合并。

## 设计改动

让同一份工程在 IDE、命令行和 MCP 中得到相同的结果。把工程读写、依赖解析和目标选择放在共享层。界面负责交互，命令行负责参数，MCP 负责会话和权限。

修改语言功能时，先明确语法和诊断，再处理代码生成和运行时行为。新增内置命令要保持已有编号稳定，同时检查补全、参数提示和跳转。只依赖文本或数值的功能应能在没有图形界面的环境里验证。

## 验证改动

先按[构建说明](README.md#从源码构建)准备开发环境。

```sh
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

调试时可先只测相关功能。使用 Ninja 构建后，在仓库根目录运行 `build/e_tests --list` 查看核心测试组。例如，`build/e_tests project modules` 只验证工程和模块。改了自动补全或编辑器时，可以运行下面的命令。

```sh
ctest --test-dir build -C Release --output-on-failure -R "^(completion|editor_model|ui|ui_tables_hidpi)$"
```

变更工程读写时同时检查保存和再打开的结果。变更编译器时覆盖诊断和运行结果。修改模块时，直接检查整个模块工程，避免漏掉调用方没有用到的子程序。
