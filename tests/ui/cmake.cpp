#include "suite.hpp"
#include <QtEndian>

namespace e::ide {
void UiTest::cmakeProject(const Str &generator) {
    auto base = (generator.isEmpty() || generator.startsWith("Visual Studio"))
                    ? QCoreApplication::applicationDirPath()
                    : QDir::tempPath();
    BuildDirectory folder(QDir(base).filePath("e_ui_tests-XXXXXX"));
    check(folder.isValid(), "CMake 临时目录");
    auto path = folder.filePath("示例 项目/循环求和.eproj");
    auto p = Project::read("examples/循环求和/循环求和.eproj");
    p.write(path);
    Workbench w;
    w.show();
    w.open(path);
    flush();
    auto click = [&](const Str &id) {
        auto a = w.findChild<QAction *>(id);
        check(a && a->isEnabled(), "CMake 菜单动作 " + id);
        a->trigger();
        flush();
    };
    auto finish = [&](bool debug = false) {
        QElapsedTimer timer;
        timer.start();
        while (w.stopAction->isEnabled() && !w.paused && timer.elapsed() < 90000)
            QTest::qWait(10);
        auto log = w.log->toPlainText();
        check(w.paused == debug && w.cmake.task == Workbench::CMakeTask::Idle &&
                  w.stopAction->isEnabled() == debug,
              "等待 CMake 或运行结束\n" + log);
        return log;
    };
    auto file = QFileInfo(path).absolutePath() + "/CMakeLists.txt";
    check(w.cmakeMenu->isEnabled() && !w.useCMake->isChecked() && !QFileInfo(file).exists(),
          "打开普通工程不生成 CMake 项目");
    click("cmakeCreate");
    auto text = readFile(file);
    click("cmakeCreate");
    check(w.log->toPlainText().contains("已存在") && readFile(file) == text, "保留已有 CMake 文件");
    w.cmake.generator = generator;
    click("cmakeConfigure");
    auto log = finish();
    check(w.cmake.configured && w.cmake.target == "app" && w.cmake.targets.value("app") == "program",
          "配置并识别目标\n" + log);
    bool selected = false;
    QTimer::singleShot(0, &w, [&] {
        auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!d)
            return;
        auto target = d->findChild<QComboBox *>("cmakeTarget");
        selected = target && target->currentText() == "app" && target->findText("app") >= 0;
        d->accept();
    });
    click("cmakeSettings");
    check(selected, "构建设置中列出目标");
    w.activate("源码/程序集1.ecc", 6);
    w.editor()->toggleBreakpoint();
    click("useCMake");
    w.runAction->trigger();
    finish(true);
    check(w.editor()->textEdit()->textCursor().blockNumber() == 5 && w.debugSocket,
          "CMake Debug 产物命中源文件断点");
    w.runAction->trigger();
    log = finish();
    check(log.contains("合计为 28") && log.contains("退出码 0") && !log.contains("ECC_RUN=hex:") &&
              !log.contains("ECC_LOG=hex:") && log.contains("循环求和.eproj"),
          "从 CMake 启动并继续执行，输出中显示中文路径而非编码内容\n" + log);
    w.editor()->toggleBreakpoint();
    auto c = w.editor()->textEdit()->document()->find("合计为");
    c.insertText("和是");
    click("cmakeRun");
    log = finish();
    check(log.contains("和是 28") && !w.modified, "自动保存后重新构建\n" + log);
    c = w.editor()->textEdit()->document()->find("返回 (0)");
    c.insertText("返回 (CMAKE_STATUS)");
    saveFile(file, text + "\ntarget_compile_definitions(app PRIVATE CMAKE_STATUS=0)\n");
    w.checkAction->trigger();
    log = finish();
    check(log.contains("app_ecc_check") && log.contains("退出码 0") && !log.contains("正在运行") &&
              !w.modified,
          "勾选 CMake 后检查程序应使用目标宏且不启动程序\n" + log);

    c = w.editor()->textEdit()->document()->find("CMAKE_STATUS");
    c.insertText("未声明的测试值");
    click("cmakeCheck");
    log = finish();
    check(log.contains("CMake 检查失败") && log.contains("程序集1.ecc:") &&
              log.contains("未声明的变量 未声明的测试值") && !log.contains("正在运行"),
          "构建失败时保留中文位置和诊断\n" + log);
    c = w.editor()->textEdit()->document()->find("未声明的测试值");
    c.insertText("CMAKE_STATUS");

    saveFile(file, text + R"cmake(
easy_add_executable(other PROJECT "循环求和.eproj")
target_compile_definitions(other PRIVATE CMAKE_STATUS=0)
)cmake");
    QTimer choose;
    bool offered = false;
    QObject::connect(&choose, &QTimer::timeout, &w, [&] {
        auto dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
        if (!dialog || dialog->objectName() != "cmakeSelectTarget")
            return;
        auto names = dialog->comboBoxItems();
        offered = names.contains("app") && names.contains("other");
        dialog->setTextValue("other");
        dialog->accept();
    });
    choose.start(10);
    click("cmakeCheck");
    log = finish();
    choose.stop();
    check(offered && w.cmake.target == "other" && w.cmake.explicitTarget &&
              log.contains("other_ecc_check") && log.contains("退出码 0"),
          "同一工程的多个目标应由用户选择\n" + log);

    auto elsewhere = QFileInfo(path).absolutePath() + "/其他/其他.eproj";
    p.write(elsewhere);
    saveFile(file, text + "\neasy_add_executable(other PROJECT \"其他/其他.eproj\")\n");
    click("cmakeRun");
    log = finish();
    check(!log.contains("正在运行") && !w.debugSocket && log.contains("属于其他工程"),
          "同名目标改指其他工程后不得沿用旧选择运行\n" + log);
    auto settings = [&](const Str &source, const Str &name) {
        bool changed = false;
        QTimer::singleShot(0, &w, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto root = dialog->findChild<QLineEdit *>("cmakeSource");
            auto target = dialog->findChild<QComboBox *>("cmakeTarget");
            if (root && target) {
                if (!source.isEmpty())
                    root->setText(source);
                if (!name.isEmpty())
                    target->setCurrentText(name);
                changed = true;
            }
            dialog->accept();
        });
        click("cmakeSettings");
        check(changed, "修改 CMake 源码目录或目标");
    };
    auto foreign = p.writeCMake(elsewhere);
    saveFile(foreign,
             readFile(foreign) +
                 "\nadd_custom_target(prepare COMMAND \"${CMAKE_COMMAND}\" -E echo CUSTOM_READY)\n");
    settings(QFileInfo(elsewhere).absolutePath(), {});
    click("cmakeBuild");
    log = finish();
    check(w.cmake.target.isEmpty() && !log.contains("正在构建") && !w.cmake.explicitTarget,
          "更换源码目录后无匹配项不得默认构建所有目标\n" + log);
    settings({}, "prepare");
    click("cmakeBuild");
    log = finish();
    check(log.contains("CUSTOM_READY") && log.contains("退出码 0"), "显式指定自定义目标可构建\n" + log);
    click("cmakeCheck");
    log = finish();
    check(!log.contains("CUSTOM_READY") && !log.contains("正在检查"), "检查不能执行任意自定义目标");
    settings(QFileInfo(path).absolutePath(), {});
    saveFile(file, text);
    c = w.editor()->textEdit()->document()->find("返回 (CMAKE_STATUS)");
    c.insertText("返回 (错误的变量)");
    click("cmakeRun");
    log = finish();
    check(log.contains("失败") && !log.contains("正在运行") && !w.debugSocket,
          "构建失败不得运行旧产物\n" + log);
    w.closeProject();
    check(!w.cmakeMenu->isEnabled() && w.cmake.targets.isEmpty() && !w.useCMake->isChecked(),
          "关闭工程重置 CMake 会话");
    w.open(path);
    check(w.process.state() == QProcess::NotRunning && w.cmake.targets.isEmpty() &&
              w.cmake.entries.isEmpty() && w.cmake.target.isEmpty() && !w.cmake.explicitTarget,
          "重开工程不执行 CMake 脚本，也不继承目标");
    auto mod = Project::createModule("校验");
    mod.files[mod.paths("源码").first()] = R"ecc(.版本 2
.程序集 工具
.子程序 _启动子程序, 整数型
_临时子程序 ()
返回 (0)
.子程序 _临时子程序
调试输出 (“ModuleTest”, 数据 ())
.子程序 数据, 整数型, 公开
返回 (MODULE_STATUS)
)ecc";
    auto module = folder.filePath("模块/校验.eproj");
    mod.write(module);
    auto script = mod.writeCMake(module);
    saveFile(script,
             readFile(script) +
                 "\nset_property(TARGET module APPEND PROPERTY COMPILE_DEFINITIONS MODULE_STATUS=5)\n");
    w.open(module);
    w.cmake.generator = generator;
    click("cmakeCheck");
    log = finish();
    check(log.contains("退出码 0") && !QFileInfo::exists(w.cmake.build + "/modules/Debug/校验.ec") &&
              log.contains("module_ecc_check") && !log.contains("正在运行"),
          "易模块检查应校验对应配置且不写入构建产物\n" + log);
    click("cmakeRun");
    log = finish();
    check(log.count("ModuleTest 5") == 1 && log.contains("退出码 0") &&
              !QFileInfo::exists(w.cmake.build + "/modules/Debug/校验.ec"),
          "CMake 单独运行易模块按目标展开宏，不发布 .ec\n" + log);
    click("cmakeBuild");
    log = finish();
    check(log.contains("退出码 0") && QFileInfo::exists(w.cmake.build + "/modules/Debug/校验.ec") &&
              !readFile(w.cmake.build + "/modules/Debug/校验.ec").contains("ModuleTest"),
          "构建易模块应生成对应配置的 .ec\n" + log);

    auto lib = Project::createSupport("算法");
    lib.files[lib.paths("源码").first()].replace("返回 (0)", "返回 (SUPPORT_STATUS)");
    auto source = folder.filePath("源码 支持库/算法.eproj");
    lib.write(source);
    w.open(source);
    click("cmakeCreate");
    script = QFileInfo(source).absolutePath() + "/CMakeLists.txt";
    check(readFile(script).contains("easy_add_support_library(support PROJECT") &&
              !w.findChild<QAction *>("cmakeRun")->isEnabled(),
          "支持库生成 CMake 静态库目标，禁用运行");
    saveFile(script,
             readFile(script) + "\ntarget_compile_definitions(support PRIVATE SUPPORT_STATUS=31)\n");
    w.cmake.generator = generator;
    click("useCMake");
    w.checkAction->trigger();
    log = finish();
    check(w.cmake.target == "support" && w.cmake.targets.value("support") == "support" &&
              log.contains("support_ecc_check") && log.contains("退出码 0") && !log.contains("正在运行"),
          "支持库目标检查读取 CMake 编译选项\n" + log);
    w.buildAction->trigger();
    log = finish();
    QDirIterator archives(w.cmake.build, {"*算法.a", "*算法.lib"}, QDir::Files,
                          QDirIterator::Subdirectories);
    check(log.contains("退出码 0") && !log.contains("正在运行") && archives.hasNext() &&
              QFileInfo(archives.next()).size() > 0,
          "支持库 CMake 构建生成静态库\n" + log);
    const auto group = folder.filePath("组件组");
    auto duration = Project::read("examples/源码模块/时长/时长.eproj");
    auto child = group + "/时长/时长.eproj";
    duration.write(child);
    saveFile(group + "/时长/CMakeLists.txt", readFile("examples/源码模块/时长/CMakeLists.txt"));
    saveFile(group + "/CMakeLists.txt", R"cm(cmake_minimum_required(VERSION 3.20)
project(Parent LANGUAGES CXX)
find_package(EasyLanguage CONFIG REQUIRED)
add_subdirectory("时长")
easy_add_executable(example PROJECT "使用/示例.eproj" MODULES duration)
)cm");
    auto client = Project::read("examples/源码模块/示例.eproj");
    client.index["模块"] = List{"../时长/时长.eproj"};
    auto nested = group + "/使用/示例.eproj";
    client.write(nested);
    w.open(child);
    w.cmake.generator = generator;
    check(QFileInfo(w.cmake.source) == QFileInfo(group) && !w.cmake.configured,
          "按字面 add_subdirectory 找到源码模块根目录，打开时不运行 CMake");
    click("cmakeCheck");
    log = finish();
    check(w.cmake.target == "duration" && w.cmake.targets.value("duration") == "source_module" &&
              log.contains("duration_ecc_check") && log.contains("退出码 0"),
          "源码模块目标可以单独检查\n" + log);
    click("cmakeBuild");
    log = finish();
    check(log.contains("退出码 0") && !QFileInfo::exists(w.cmake.build + "/modules"),
          "源码模块单独构建无需 .ec\n" + log);
    click("cmakeRun");
    log = finish();
    check(log.count("时长模块自测 3723") == 1 && log.contains("退出码 0"),
          "CMake 可以直接运行子目录的源码模块\n" + log);
    w.open(nested);
    w.cmake.generator = generator;
    check(QFileInfo(w.cmake.source) == QFileInfo(group), "应用子目录使用声明该目标的 CMakeLists.txt");
    click("cmakeRun");
    log = finish();
    check(w.cmake.target == "example" && log.contains("3723 秒") && !log.contains("时长模块自测") &&
              log.contains("退出码 0"),
          "从主工程运行带子目录源码模块的程序\n" + log);
    w.close();
}

void UiTest::cmakeWindows(const Str &path, const Str &target) {
    Workbench w;
    BuildDirectory folder(QCoreApplication::applicationDirPath() + "/cross-XXXXXX");
    check(folder.isValid(), "创建交叉编译目录");
    w.show();
    w.open(path, false);
    flush();
    const auto expected = MacroTarget::parse(target);
    const auto key = expected.name() == MacroTarget::host().name() ? Str("host") : target;
    auto action = w.findChild<QAction *>("buildTarget-" + key);
    check(action, "找不到编译目标 " + target);
    action->trigger();
    check(w.buildTarget.name() == expected.name(), "未切换到 " + expected.name());
    w.cmake.build = folder.path();
    w.cmake.config = "Release";
    const auto run = w.buildTarget.runnableHere();
    w.findChild<QAction *>(run ? "cmakeRun" : "cmakeBuild")->trigger();
    QElapsedTimer timer;
    timer.start();
    while (w.stopAction->isEnabled() && timer.elapsed() < 180000)
        QTest::qWait(30);
    auto log = w.log->toPlainText();
    std::printf("%s\n", log.right(900).toUtf8().constData());
    check(w.cmake.task == Workbench::CMakeTask::Idle && !w.stopAction->isEnabled() &&
              w.cmake.targets.value(w.cmake.target) == "program" && log.contains("退出码 0") &&
              !w.modified && (!run || log.contains("正在运行")),
          "IDE 的 " + target + " CMake 构建未完成\n" + log.right(1600));
    QDirIterator files(folder.path(), {"*.exe"}, QDir::Files, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const auto name = files.next();
        if (name.contains("/CMakeFiles/"))
            continue;
        const auto pe = readFile(name);
        if (pe.size() < 64 || !pe.startsWith("MZ"))
            continue;
        auto offset = qFromLittleEndian<quint32>(pe.constData() + 60);
        if (offset > quint32(pe.size() - 26) || pe.mid(int(offset), 4) != Bytes("PE\0\0", 4))
            continue;
        auto machine = qFromLittleEndian<quint16>(pe.constData() + offset + 4);
        auto magic = qFromLittleEndian<quint16>(pe.constData() + offset + 24);
        if (expected.bits() == 32 ? (machine == 0x14c && magic == 0x10b)
                                  : (machine == 0x8664 && magic == 0x20b))
            return;
    }
    fail("CMake 没有生成 " + expected.name() + " 程序");
}
} // namespace e::ide
