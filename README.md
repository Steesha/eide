# 易语言 · ECC

这个项目有两个入口。 `eide` 是 Qt Widgets 桌面编辑器，`ecc` 负责工程转换、词法分析和本机编译。两者共用工程模型、词法分析器和语法树。工程可以直接交给 Git 管理。

## 构建与运行

使用 C++17、CMake 3.20 以上、Qt 5.15（Widgets、Network 和 Test）、Boost 头文件（Multiprecision 和 Math）以及带开发头文件和 CMake 配置的 LLVM。已用 macOS arm64 上的 LLVM 23、Debian arm64 和 Windows x64 上的 LLVM 19 构建。Boost 安装在其他位置时可传入 `-DECC_BOOST_INCLUDE_DIR=包含boost目录的路径`。Homebrew 安装的 `qt@5` 和 `llvm` 会自动被查找，其他路径可以用 `CMAKE_PREFIX_PATH`、`LLVM_DIR` 指定。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j1
ctest --test-dir build --output-on-failure -j1
build/eide examples/窗口问候/窗口问候.eproj
build/ecc run examples/循环求和/循环求和.eproj
```

macOS 也可打开 `build/易语言.app`。开发构建使用本机的 Qt、LLVM 和 C++ 链接器。运行时需保留 `ecc` 同目录下的静态运行库。IDE 可切换表格式编辑和源码编辑，双击设计器中的控件进入事件子程序，F5 构建并运行当前编辑内容。

## 在表格里写代码

声明表、语句和展开的参数共用一份可连续编辑的文档。打开 [窗口问候](examples/窗口问候/窗口问候.eproj)，在窗口程序集的子程序内试写 `bq1.bt = "1"`。输入 `bq1.` 时会出现标签组件的成员，接着输入 `bt` 可选中标题。回车得到 `标签1.标题 ＝ “1”`。输入 `bq1.ks=jia` 可得到 `标签1.可视 ＝ 假`。字符串和注释里的缩写原样保留。

| 操作 | 效果 |
| --- | --- |
| 空格、Tab、上下键 | 空格填入当前候选，Tab 或方向键进入列表，选定后回车填词。可用 Ctrl+Space 主动唤起补全 |
| 回车、Shift+Enter | 整理整行，前者换行，后者留在本行。比如 `xxk` 补出 `信息框 (, 0, , )` |
| `rg`、`rgz`、`pd`、`jcxhs` | 生成如果、如果真、判断、计次循环的结构。分支和循环体自动缩进 |
| 单击行号右边的 `+` 或 Alt+Enter | 展开命令、赋值或运算。可继续展开嵌套表达式。用鼠标、上下键或 Tab 进入参数，Esc 返回语句 |
| Ins、F10 | 在语句区插行、删行。在可变参数中插入和删除项，最后一项回车追加。固定参数按 F10 清空。调试暂停时 F10 单步执行 |
| Ctrl+L、Ctrl+G、Ctrl+N | 加入局部变量、全局变量、当前单元。声明表内用 Tab 换列 |
| Ctrl+K、Ctrl+M | 屏蔽、解除屏蔽选中的语句 |
| Ctrl+B 或 F12、Ctrl+J | 查看定义、返回原位置 |
| Ctrl+F6、F6、Shift+F6 | 切换书签、到下一书签、到上一书签 |
| Ctrl+F、Ctrl+H、Ctrl+Shift+F | 查找、替换、跨文件搜寻。搜寻结果可双击跳转，跨文件替换可以逐页撤销 |
| Ctrl+Shift+T | 切换到完整源码，可直接编辑版本、支持库和流程结束指令 |

macOS 的菜单快捷键以界面显示的 ⌘ 为准。工具菜单里的系统配置可选择首拼及全拼、双拼或英文，修改名称输入词组、语句行间距、流程线和参数标签。剪辑历史只在内存中保留由本 IDE 源码页复制的内容。展开、折叠和移动光标都不会将显示用的行号、连线或参数标签写入 `.ecc`。

## 工程

每个 UTF-8 JSON 格式的 `.eproj` 记录名称、类型、有序文件列表以及导入旧程序时需要的还原信息。所有路径相对于工程文件。新建的示例见 [窗口问候](examples/窗口问候/窗口问候.eproj) 和 [循环求和](examples/循环求和/循环求和.eproj)。

| 路径 | 内容 |
| --- | --- |
| 源码/*.ecc | UTF-8 纯文本，每个程序集、类或一组公共声明可单独成文件 |
| 窗口/*.efrm | 窗口和组件的名称、坐标、属性、所属程序集和资源引用 |
| 支持库/*.elib | 库标识、版本和所用命令、类型、常量的编号映射 |
| 资源/* | 独立的图片、声音、字节数据等原文件 |

```sh
build/ecc new 我的程序/我的程序.eproj
build/ecc import installed/e/lib/krnln/samples/第一个程序.e 导入/第一个程序.eproj
build/ecc export 导入/第一个程序.eproj 还原.e
build/ecc verify installed/e --disk
```

导出易模块时使用 `.ec` 扩展名。命令行默认保护已有输出文件。转换旧工程时请保留整个工程目录。旧文件中已有的对象编号、窗口私有属性、编辑器段、空白备注位置和不规则指令编码需要工程中的还原信息。导入器保留未知数据，导出器对源码变动重新编码。编译模块若已丢失私有名称，源码用 `_符号_编号` 表示这些引用。仅支持未加密的 CNWTEPRG 容器。

`verify --disk` 在临时目录写入每个工程，从磁盘重新加载，再脱离原支持库写出二进制并逐字节比较。原安装目录可放在 `installed/e`，也可设置 `ECC_LIB` 指向含 `krnln.fne` 的支持库目录。解析器静态读取 FNE 的 SDK 表，不加载其中的 DLL 代码。安装包、图标和原版示例均不随源码分发。

## 词法分析与编译

```sh
build/ecc tokens examples/循环求和/源码/运算.ecc --json
build/ecc check examples/窗口问候/窗口问候.eproj
build/ecc ir examples/循环求和/循环求和.eproj
build/ecc object examples/循环求和/循环求和.eproj 求和.o
build/ecc build examples/窗口问候/窗口问候.eproj 问候
```

`Lexer` 产生含空白、换行、注释和文件尾的 token 流。JSON Lines 输出中 `raw` 是原文，`spelling` 是归一化拼写。字节范围从零开始，按 UTF-8 计算。编辑器偏移和长度按 UTF-16 计数，行列从一开始。语法解析和高亮共用这个词法层。

编译器把语法树降为 LLVM IR，校验后用宿主目标机生成对象文件，再与运行库链接。支持常用标量、文本、部分字节集和日期操作、数组、条件和循环、递归、参考参数、常量、资源以及一部分控件和事件。命令行可用 `--ecc-test`、`--click=按钮1`、`--read=标签1.标题` 等运行参数自动测试自己编译的窗口程序。

格式往返、LLVM 检查和实际运行分别测试。尚不能把全部原版样例编译为本机程序。自定义类型、类、部分事件、扩展组件、DLL 命令和第三方支持库的原生实现仍需完善。遇到未实现的语义时编译器会报错。
