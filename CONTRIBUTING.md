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

提交钩子读取暂存内容，不会自动改动或重新暂存文件。只提交部分改动时，先确认 `git diff --cached` 中的内容。推送和合并请求都会触发全量格式检查，检查通过后再合并。

## 验证改动

先按[构建说明](README.md#从源码构建)准备开发环境。

```sh
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

修复缺陷时先写一个能稳定触发它的小例子。变更工程读写时同时检查保存和再打开的结果。变更编译器时覆盖诊断和运行结果。涉及多平台时，分别说明在哪些目标上完成了检查、链接和实际运行。

提交说明写清用户遇到的问题、现在的行为和验证方式。复现用例应能独立运行，避免带入个人路径、私有工程、连接地址中的访问码或本机构建产物。
