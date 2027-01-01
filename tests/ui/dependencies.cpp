#include "suite.hpp"

namespace e::ide {
void UiTest::conditionalLibraryDialog() {
    QTemporaryDir temp;
    check(temp.isValid(), "条件支持库临时目录");
    const auto file = temp.filePath("独立.ecc"), name = Str("分支接口");
    const auto sdk = Str("installed/e/lib/BmpOperate.fne");
    const auto location = temp.filePath("文件/分支接口.fne");
    const bool localSdk = QFileInfo::exists(sdk);
    if (localSdk)
        check(QDir().mkpath(temp.filePath("文件")) && QFile::copy(sdk, location), "准备待定位的接口");
    saveFile(file,
             ".版本 2\n#ifdef WIN32\n.支持库 分支接口\n#endif\n.程序集 检查\n.子程序 演示\n返回 ()\n");
    Workbench w;
    w.open(file, false);
    w.show();
    flush();
    const auto start = w.project;
    auto exercise = [&](bool locate) {
        bool switched = false;
        QTimer watchdog;
        watchdog.setInterval(5000);
        QObject::connect(&watchdog, &QTimer::timeout, &w, [] {
            if (auto modal = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
                modal->reject();
        });
        watchdog.start();
        QTimer::singleShot(0, &w, [&] {
            auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d)
                return;
            auto selector = d->findChild<QComboBox *>("dependencyTarget");
            auto table = d->findChild<QTreeWidget *>("references");
            auto browse = d->findChild<QPushButton *>("locate");
            if (!selector || !table || !browse) {
                d->reject();
                return;
            }
            auto rows = [&] {
                return table->findItems(name, Qt::MatchExactly);
            };
            auto host =
                selector->currentData().toString() == MacroTarget::host().name() && rows().isEmpty();
            selector->setCurrentIndex(selector->findData(MacroTarget::legacy().name()));
            switched = host && rows().size() == 1 && table->currentItem() == rows().first() &&
                       browse->isEnabled() && table->currentItem()->text(3).contains(name + ".fne");
            if (!switched || !locate) {
                d->reject();
                return;
            }
            QTimer::singleShot(30, d, [&] {
                auto modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (auto picker = qobject_cast<QFileDialog *>(modal)) {
                    picker->setDirectory(QFileInfo(location).absolutePath());
                    picker->selectFile(location);
                    if (auto edit = picker->findChild<QLineEdit *>("fileNameEdit"))
                        edit->setText(location);
                    modal->accept();
                } else if (modal)
                    modal->reject();
            });
            browse->click();
            selector->setCurrentIndex(0);
            switched &= rows().isEmpty();
            d->accept();
        });
        w.manageDependencies();
        flush();
        check(switched, "依赖管理可选择 Windows x86 并定位该分支的支持库，切回本机后仍隐藏");
    };
    exercise(false);
    check(!w.modified && w.project.index == start.index && w.project.files == start.files,
          "取消跨目标定位不修改工程");
    if (!localSdk)
        return;
    exercise(true);
    const auto libraries = w.project.paths("支持库");
    check(w.modified && !w.canSaveSingleSource() && libraries.size() == 1 &&
              json(w.project.files.value(libraries.first()))["按源码引用"].toBool() &&
              w.dependencies.nativeTargets() == allPlatforms() && w.dependencies.legacyErrors.isEmpty() &&
              w.program->findItems(" （本机未启用）", Qt::MatchEndsWith | Qt::MatchRecursive).size() == 1,
          "单文件工程保存非本机库的位置，程序树标注未启用，原格式可以解析");
    bool folderPrompt = false;
    QTimer::singleShot(0, &w, [&] {
        if (auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            folderPrompt = qobject_cast<QFileDialog *>(d) != nullptr;
            d->reject();
        }
    });
    check(!w.save(false) && folderPrompt && w.modified && w.path == file &&
              readFile(file) == start.files.first(),
          "取消另存工程时保留源码、依赖和编辑状态");
}

void UiTest::missingModules(Workbench &w, const QTemporaryDir &temp) {
    auto module = Project::create("测试模块", false);
    module.index["类型"] = "易模块";
    module.files[module.paths("源码").first()] =
        ".版本 2\n.程序集 库\n.子程序 来自模块, 整数型, 公开\n.参数 测试参数, 整数型\n返回 (测试参数 + 5)\n";
    auto actual = temp.filePath("已找到.ec");
    auto initial = temp.filePath("缺失.ec");
    saveFile(initial, encodeLegacy(module, {}));
    auto client = Project::create("调用模块", false);
    client.files[client.paths("源码").first()] =
        ".版本 2\n.程序集 测试\n.子程序 _启动子程序, 整数型\n调试输出 (来自模块 (8))\n返回 (0)\n";
    client.root = temp.path();
    Dependencies::addModule(client, initial);
    auto originalClient = encodeLegacy(client, {});
    client = decodeLegacy(originalClient, {});
    check(QFile::rename(initial, actual), "移动临时模块");
    auto testPath = temp.filePath("独立程序/调用模块.eproj");
    client.write(testPath);
    w.open(testPath, false);
    flush();
    constexpr auto match = Qt::MatchRecursive | Qt::MatchExactly;
    auto missingModule = w.program->findItems(" （未定位）", Qt::MatchRecursive | Qt::MatchEndsWith);
    check(missingModule.size() == 1 && missingModule.first()->parent()->text(0) == "模块引用表" &&
              missingModule.first()->toolTip(0).contains("缺失.ec"),
          "模块引用表标明缺失模块");
    check(w.dependencies.problems().size() == 1 && w.project.paths("源码").size() == 1 &&
              w.program->findItems("__HIDDEN_TEMP_MOD__", match).isEmpty() &&
              w.program->findItems("来自模块", match).isEmpty() &&
              w.libraries->findItems("来自模块", match).size() == 1 &&
              w.libraries->findItems("缺失.ec （已保存接口）", match).size() == 1,
          "未定位的易模块接口仅在模块引用表和支持库中出现");
    check(hasSuggestion(suggestions(w, "lzmk"), "来自模块") &&
              suggestions(w, "来自模块 (").signature.contains("测试参数") && !w.modified &&
              encodeLegacy(w.project, {}) == originalClient,
          "缺失模块仍提供首拼补全和签名，原程序保持不变");
    auto declaration = [&](bool cached) {
        auto edit = w.editor()->textEdit();
        auto command = edit->document()->find("来自模块");
        check(!command.isNull(), "找到模块调用位置");
        edit->setTextCursor(command);
        w.leftPane->hide();
        w.showLeft->setChecked(false);
        auto pages = w.docs->count();
        w.editor()->definition();
        flush();
        auto selected = w.libraries->currentItem();
        check(w.leftPane->isVisible() && w.left->currentWidget() == w.libraries && selected &&
                  selected->text(0) == "来自模块" && w.hint->toPlainText().contains("测试参数") &&
                  w.hint->toPlainText().contains("已保存的模块接口") == cached &&
                  pages == w.docs->count() && edit->textCursor().position() == command.position(),
              "查看模块定义应显示对应签名，并保留调用方 " + w.hint->toPlainText());
    };
    declaration(true);
    auto two = w.project;
    auto refs = two.index.value("模块").toArray();
    refs.append("第二个.ec");
    two.index["模块"] = refs;
    w.setProject(two, {});
    flush();
    auto rows = w.program->findItems("第二个 （未定位）", match);
    check(rows.size() == 1, "第二个模块出现在模块引用表");
    auto locateFromTree = [&](QTreeWidget *tree, QTreeWidgetItem *row, const Str &filename) {
        bool selected = false;
        QTimer::singleShot(0, &w, [&] {
            auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dlg)
                return;
            auto table = dlg->findChild<QTreeWidget *>("references");
            selected = table && table->currentItem() && table->currentItem()->text(3).contains(filename);
            dlg->reject();
        });
        tree->itemActivated(row, 0);
        check(selected, "定位指定模块 " + filename);
    };
    locateFromTree(w.program, rows.first(), "第二个.ec");
    auto cached = w.libraries->findItems("缺失.ec （已保存接口）", match);
    check(cached.size() == 1, "支持库页保留第一个模块");
    locateFromTree(w.libraries, cached.first(), "缺失.ec");
    bool shown = false, chooser = false;
    QTimer watchdog;
    watchdog.setInterval(2500);
    QObject::connect(&watchdog, &QTimer::timeout, &w, [&] {
        if (auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            qWarning() << "意外弹窗" << dlg->windowTitle();
            if (auto msg = qobject_cast<QMessageBox *>(dlg))
                qWarning() << msg->text();
            dlg->reject();
        }
    });
    watchdog.start();
    QTimer::singleShot(0, &w, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto items = dialog->findChild<QTreeWidget *>("references");
        auto button = dialog->findChild<QPushButton *>("locate");
        shown = items && items->currentItem() && items->currentItem()->text(3).contains("缺失.ec") &&
                button && button->isEnabled();
        if (shown) {
            QTimer::singleShot(30, &w, [&] {
                auto modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (auto picker = qobject_cast<QFileDialog *>(modal)) {
                    chooser = true;
                    picker->setDirectory(temp.path());
                    picker->selectFile(actual);
                    if (auto edit = picker->findChild<QLineEdit *>("fileNameEdit"))
                        edit->setText(actual);
                    modal->accept();
                } else if (modal)
                    modal->reject();
            });
            button->click();
        }
        dialog->accept();
    });
    w.open(testPath);
    flush();
    check(shown && chooser && w.dependencies.problems().isEmpty() && w.modified,
          Str("缺失模块定位对话框 %1 %2 %3 ").arg(shown).arg(chooser).arg(w.modified) +
              w.dependencies.problems().join(" "));
    check(hasSuggestion(suggestions(w, "来自"), "来自模块") &&
              w.libraries->findItems("来自模块", match).size() == 1 &&
              w.libraries->findItems("缺失.ec （已保存接口）", match).isEmpty(),
          "已定位的模块替换接口缓存，只提供一次补全");
    declaration(false);
    check(w.save(false), "保存模块路径");
    w.open(testPath);
    flush();
    check(!w.modified && w.dependencies.problems().isEmpty(), "重新打开后记住模块位置");
    w.runAction->trigger();
    QElapsedTimer timer;
    timer.start();
    while (w.stopAction->isEnabled() && timer.elapsed() < 30000)
        QTest::qWait(15);
    const auto log = w.log->toPlainText();
    check(log.contains("13") && log.contains("退出码 0"), "IDE 编译时保留相对模块路径\n" + log);
    auto broken = Project::read(testPath);
    broken.add("支持库", "支持库/依赖.elib", dump({{"名称", "缺少的支持库"}}));
    broken.write(testPath, true);
    bool libPrompt = false;
    QTimer::singleShot(0, &w, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto items = dialog->findChild<QTreeWidget *>("references");
        libPrompt =
            items && items->currentItem() && items->currentItem()->text(3).contains("缺少的支持库.fne");
        dialog->reject();
    });
    w.open(testPath);
    flush();
    check(libPrompt && w.editor() && !w.modified && !w.dependencies.problems().isEmpty(),
          "缺少支持库时允许继续编辑");
}
} // namespace e::ide
