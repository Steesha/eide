# 参与开发

提交前请用同一版工具整理代码，并为行为变化补上能复现问题的测试。让格式整理、结构调整和功能变更各自形成独立提交，方便审查和回退。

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

修复缺陷时先写一个能稳定触发它的小例子。变更工程读写时同时检查保存和再打开的结果。变更编译器时覆盖诊断和运行结果。涉及多平台时，分别说明在哪些目标上完成了检查、链接和实际运行。

提交说明写清用户遇到的问题、现在的行为和验证方式。复现用例应能独立运行，避免带入个人路径、私有工程、连接地址中的访问码或本机构建产物。
