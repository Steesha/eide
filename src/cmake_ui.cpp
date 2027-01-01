#include "workbench.hpp"
#include "cmake_paths.hpp"

namespace e::ide {
namespace {
Str absolute(const Str &folder, const Str &name) {
    return QDir::cleanPath(QDir(folder).absoluteFilePath(QDir::fromNativeSeparators(name)));
}
Str defaultBuild(const Str &source, const Str &config, const MacroTarget &target) {
    const auto suffix = target.name() == MacroTarget::host().name() ? Str{} : "-" + target.name().toLower();
    return absolute(source, "build/ecc-" + config.toLower() + suffix);
}
// Suggest a parent build only when it literally declares this project or
// adds the directory containing its CMake target. Opening an editor must
// never configure a project or evaluate variables in its build scripts.
Str cmakeSource(const Str &path) {
    QFileInfo entry(path);
    auto dir = entry.absoluteDir();
    auto source = dir.absolutePath();
    if (entry.suffix().compare("eproj", Qt::CaseInsensitive))
        return source;
    const auto flags = QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption;
    static const QRegularExpression root(R"(^[ \t]*project\s*\()", flags);
    static const QRegularExpression item(
        R"cm(^[ \t]*easy_add_(?:executable|source_module|module|support_library)\s*\([^()#]*?\bPROJECT\s+(?:"([^"]+)"|([^\s)]+)))cm",
        flags);
    static const QRegularExpression child(R"cm(^[ \t]*add_subdirectory\s*\(\s*(?:"([^"]+)"|([^\s)]+)))cm",
                                          flags);
    bool declared = false;
    do {
        QFile file(dir.filePath("CMakeLists.txt"));
        if (file.open(QIODevice::ReadOnly)) {
            auto text = Str::fromUtf8(file.read(1024 * 1024));
            auto matches = [&](const QRegularExpression &pattern, const Str &target) {
                auto it = pattern.globalMatch(text);
                while (it.hasNext()) {
                    auto found = it.next();
                    auto name = found.captured(1) + found.captured(2);
                    if (!name.contains('$') && absolute(dir.absolutePath(), name) == target)
                        return true;
                }
                return false;
            };
            if (matches(item, entry.absoluteFilePath()) || (declared && matches(child, source))) {
                source = dir.absolutePath();
                declared = true;
            }
            if (root.match(text).hasMatch())
                break;
        }
        if (dir.exists(".git"))
            break;
    } while (dir.cdUp());
    return source;
}
} // namespace
void Workbench::changeBuildTarget(const MacroTarget &target) {
    if (cmake.build == defaultBuild(cmake.source, cmake.config, buildTarget))
        cmake.build = defaultBuild(cmake.source, cmake.config, target);
    buildTarget = target;
    for (auto item : targetMenu->actions())
        if (item->isCheckable())
            item->setChecked(item->data() == target.name());
    cmake.configured = false;
}
void Workbench::createCMakeMenu(QMenu *build) {
    cmakeMenu = build->addMenu("CMake");
    cmakeMenu->setObjectName("cmakeMenu");
    auto add = [&](const Str &label, const Str &id, std::function<void()> fn) {
        auto action = cmakeMenu->addAction(label);
        action->setObjectName(id);
        connect(action, &QAction::triggered, this, [this, fn] { guarded(fn); });
        return action;
    };
    add("创建 CMakeLists.txt", "cmakeCreate", [this] {
        sync();
        if ((modified || !path.endsWith(".eproj", Qt::CaseInsensitive)) &&
            !save(!path.endsWith(".eproj", Qt::CaseInsensitive)))
            return;
        auto dest = project.writeCMake(path);
        resetCMake();
        showInfo("已创建 " + dest + "\n选择“编译 → CMake → 配置”或直接构建。", true);
    });
    add("构建设置和目标...", "cmakeSettings", [this] { cmakeSettings(); });
    cmakeMenu->addSeparator();
    add("配置", "cmakeConfigure", [this] { cmakeStart(CMakeTask::Configure); });
    add("检查程序", "cmakeCheck", [this] { cmakeStart(CMakeTask::Check); });
    add("构建", "cmakeBuild", [this] { cmakeStart(CMakeTask::Build); });
    add("构建并运行", "cmakeRun", [this] {
        debugMode = "run";
        cmakeStart(CMakeTask::Run);
    });
    cmakeMenu->addSeparator();
    useCMake = add("本次打开期间用 CMake 检查、编译和运行", "useCMake", [this] {
        showInfo(useCMake->isChecked() ? "本项目改用 CMake，检查或构建前会保存修改。"
                                       : "本项目使用 ECC 直接编译。",
                 true);
    });
    useCMake->setCheckable(true);
}
void Workbench::resetCMake() {
    cmake = CMakeState{};
    cmakeMenu->setEnabled(projectOpen && process.state() == QProcess::NotRunning);
    useCMake->setChecked(false);
    cmakeMenu->findChild<QAction *>("cmakeRun")->setEnabled(runnable());
    useCMake->setText(runnable() ? "本次打开期间用 CMake 检查、编译和运行"
                                 : "本次打开期间用 CMake 检查和构建");
    if (!projectOpen)
        return;
    cmake.tool = QStandardPaths::findExecutable("cmake");
    if (cmake.tool.isEmpty())
        cmake.tool = ECC_CMAKE;
    if (path.isEmpty())
        return;
    cmake.source = cmakeSource(path);
    cmake.build = defaultBuild(cmake.source, cmake.config, buildTarget);
}
void Workbench::cmakeSettings() {
    QDialog dialog(this);
    dialog.setWindowTitle("CMake 构建设置");
    dialog.setObjectName("cmakeSettingsDialog");
    auto form = new QFormLayout(&dialog);
    auto location = [&](const Str &label, const Str &value, bool exe) {
        auto row = new QHBoxLayout;
        auto field = new QLineEdit(QDir::toNativeSeparators(value));
        field->setMinimumWidth(360);
        auto browse = new QPushButton("浏览...");
        row->addWidget(field);
        row->addWidget(browse);
        connect(browse, &QPushButton::clicked, &dialog, [&, field, exe] {
            auto file = exe ? QFileDialog::getOpenFileName(&dialog, "选择 cmake", field->text())
                            : QFileDialog::getExistingDirectory(&dialog, "选择目录", field->text());
            if (!file.isEmpty())
                field->setText(QDir::toNativeSeparators(file));
        });
        form->addRow(label, row);
        return field;
    };
    auto tool = location("CMake 程序", cmake.tool, true);
    auto source = location("源码目录", cmake.source, false);
    source->setObjectName("cmakeSource");
    auto output = location("构建目录", cmake.build, false);
    auto config = new QComboBox;
    config->setObjectName("cmakeConfig");
    config->addItems({"Debug", "Release", "RelWithDebInfo", "MinSizeRel"});
    config->setCurrentText(cmake.config);
    form->addRow("配置", config);
    auto generator = new QLineEdit(cmake.generator);
    generator->setPlaceholderText("留空使用 CMake 默认值，例如 Ninja");
    form->addRow("生成器", generator);
    auto targets = new QComboBox;
    targets->setObjectName("cmakeTarget");
    targets->setEditable(true);
    targets->addItem(Str{});
    for (auto name : cmake.targets.keys()) {
        targets->addItem(name);
        const auto kind = cmake.targets.value(name);
        auto label = Str(kind == "support"         ? "支持库"
                         : kind == "source_module" ? "源码模块"
                         : kind == "module"        ? "原版易模块"
                                                   : "程序");
        targets->setItemData(targets->count() - 1, label + "    " + cmake.entries.value(name),
                             Qt::ToolTipRole);
    }
    targets->setCurrentText(cmake.target);
    targets->lineEdit()->setPlaceholderText("留空自动匹配，也可输入自定义构建目标");
    bool explicitTarget = cmake.explicitTarget;
    connect(targets, &QComboBox::currentTextChanged, &dialog,
            [&](const Str &name) { explicitTarget = !name.trimmed().isEmpty(); });
    connect(targets, qOverload<int>(&QComboBox::activated), &dialog,
            [&](int) { explicitTarget = !targets->currentText().trimmed().isEmpty(); });
    connect(source, &QLineEdit::textChanged, &dialog, [&] {
        targets->clear();
        explicitTarget = false;
    });
    form->addRow("构建目标", targets);
    auto note = new QLabel(
        "配置或构建会执行所选目录内的 CMake 脚本，请确认工程来源可信。\n构建前会保存工程。Debug 可用断点和单步调试。");
    form->addRow(note);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText("确定");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (!dialog.exec())
        return;
    auto src = absolute(QFileInfo(path).absolutePath(), source->text());
    auto cfg = config->currentText();
    auto dest = absolute(src, output->text());
    if (output->text().isEmpty() || dest == defaultBuild(cmake.source, cmake.config, buildTarget))
        dest = defaultBuild(src, cfg, buildTarget);
    require(src != dest && QFileInfo(src) != QFileInfo(dest), "请使用单独的构建目录");
    require(!tool->text().trimmed().isEmpty(), "请指定 CMake 程序。");
    if (src != cmake.source) {
        cmake.targets.clear();
        cmake.entries.clear();
    }
    cmake.tool = QDir::fromNativeSeparators(tool->text().trimmed());
    cmake.source = src;
    cmake.build = dest;
    cmake.config = cfg;
    cmake.generator = generator->text().trimmed();
    cmake.target = targets->currentText().trimmed();
    cmake.explicitTarget = explicitTarget;
    cmake.configured = false;
}
void Workbench::cmakeStart(CMakeTask task) {
    if (!projectOpen || process.state() != QProcess::NotRunning)
        return;
    require(task != CMakeTask::Run || runnable(), project.index["类型"].toString() + "不能单独运行");
    require(path.endsWith(".eproj", Qt::CaseInsensitive), "请先保存为 .eproj 工程。");
    require(QFileInfo(cmake.source + "/CMakeLists.txt").isFile(),
            "没有找到 CMakeLists.txt。请先创建或在构建设置中指定源码目录。");
    require(!cmake.tool.isEmpty(), "请在构建设置中指定 CMake 程序。");
    require(!cmake.target.startsWith('-') && !cmake.target.contains(QRegularExpression("[\\r\\n;]")),
            "无效的 CMake 目标");
    require(task != CMakeTask::Run || buildTarget.runnableHere(), "本机不能运行 " + buildTarget.name());
    if (task == CMakeTask::Run && cmake.config != "Debug")
        require(debugMode == "run", "请在 CMake 构建设置中选择 Debug 后再单步调试。");
    sync();
    if (modified && !save(false))
        return;
    cmake.task = task;
    stopping = false;
    launching = false;
    log->clear();
    process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    process.setWorkingDirectory(cmake.source);
    debugActions(false);
    // A cache can be reconfigured outside this IDE. Rediscover the source
    // entries each time, then build incrementally in the same directory.
    cmake.configuring = true;
    cmake.configured = false;
    cmake.targets.clear();
    cmake.entries.clear();
    if (!cmake.explicitTarget)
        cmake.target.clear();
    QStringList args{"-S",
                     cmake.source,
                     "-B",
                     cmake.build,
                     "-DEasyLanguage_DIR:PATH=" + QCoreApplication::applicationDirPath(),
                     "-DEasyLanguage_TARGET:STRING=" + buildTarget.name(),
                     "-DCMAKE_BUILD_TYPE:STRING=" + cmake.config};
#ifndef Q_OS_WIN
    if (buildTarget.system == "Windows" && qEnvironmentVariableIsEmpty("CMAKE_TOOLCHAIN_FILE") &&
        !QFileInfo::exists(cmake.build + "/CMakeCache.txt"))
        args << "-DCMAKE_TOOLCHAIN_FILE:FILEPATH=" + QCoreApplication::applicationDirPath() +
                    "/EasyLanguageWindows.cmake";
#endif
    if (!cmake.generator.isEmpty())
        args << "-G" << cmake.generator;
    showInfo("正在配置 CMake    " + cmake.source + "\n构建目录    " + cmake.build, true);
    cmake.outputStart = log->document()->characterCount() - 1;
#ifdef Q_OS_WIN
    if (!QFileInfo::exists(cmake.build + "/CMakeCache.txt") &&
        qEnvironmentVariableIsEmpty("CMAKE_GENERATOR_PLATFORM")) {
        auto generator =
            cmake.generator.isEmpty() ? qEnvironmentVariable("CMAKE_GENERATOR") : cmake.generator;
        if (generator.isEmpty()) {
            // Only probe after the user has requested configuration. Don't
            // block the UI, run a helper on project open, or pass -A to Ninja.
            cmake.pendingConfigure = args;
            cmake.pendingOutput.clear();
            process.start(cmake.tool, QStringList{"--help"});
            return;
        }
        args << visualStudioOptions(generator, buildTarget.cpu);
    }
#endif
    process.start(cmake.tool, args);
}
void Workbench::cmakeBuild() {
    auto target = cmake.target;
    auto kind = cmake.targets.value(target);
    auto reject = [&](const Str &message) {
        cmake.task = CMakeTask::Idle;
        debugActions(true);
        showError(message + " 请在“构建设置和目标”中选择当前工程的目标。");
    };
    if (target.isEmpty())
        return reject("CMake 没有匹配当前工程。");
    if (!kind.isEmpty() && QFileInfo(cmake.entries.value(target)) != QFileInfo(path))
        return reject("目标 " + target + " 属于其他工程。");
    // Plain custom targets may be built by name. They cannot supply the
    // current project's compiler options or relative debug source paths.
    if (cmake.task == CMakeTask::Run) {
        if (kind != "program" && kind != "module" && kind != "source_module")
            return reject("只能运行当前工程的程序或易模块目标。");
        target += "_ecc_path";
    } else if (cmake.task == CMakeTask::Check) {
        if (kind != "program" && kind != "support" && kind != "source_module" && kind != "module")
            return reject("只能检查当前工程的易语言目标。");
        target += "_ecc_check";
    }
    QStringList args{"--build", cmake.build, "--config", cmake.config, "--target", target};
    cmake.pendingOutput.clear();
#ifdef Q_OS_WIN
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("ECC_IDE_BUILD_MESSAGES", "utf8-hex");
    process.setProcessEnvironment(env);
#endif
    showInfo(Str(cmake.task == CMakeTask::Check ? "正在检查    " : "正在构建    ") + target + "    " +
                 cmake.config,
             true);
    cmake.outputStart = log->document()->characterCount() - 1;
    process.start(cmake.tool, args);
}
bool Workbench::cmakeFinished(int result, QProcess::ExitStatus status) {
    auto task = cmake.task;
    if (!cmake.pendingConfigure.isEmpty()) {
        auto args = cmake.pendingConfigure;
        cmake.pendingConfigure.clear();
        if (!result)
            args << visualStudioOptions(cmakeDefaultGenerator(cmake.pendingOutput), buildTarget.cpu);
        cmake.pendingOutput.clear();
        if (!stopping && status == QProcess::NormalExit) {
            process.start(cmake.tool, args);
            return true;
        }
    }
    if (!cmake.configuring)
        process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    bool success = !stopping && !result && status == QProcess::NormalExit;
    if (success && cmake.configuring) {
        auto lines = log->toPlainText().mid(cmake.outputStart).split('\n');
        static const QRegularExpression target(
            "^-- EasyLanguage (program|module|source_module|support) (\\S+) \\| (.+)$");
        for (const auto &line : lines) {
            auto match = target.match(line.trimmed());
            if (!match.hasMatch())
                continue;
            auto name = match.captured(2);
            cmake.targets[name] = match.captured(1);
            cmake.entries[name] = match.captured(3);
        }
        cmake.configured = true;
        cmake.configuring = false;
        if (!cmake.targets.isEmpty())
            showInfo("易语言目标    " + cmake.targets.keys().join("、"), true);
        if (!cmake.explicitTarget) {
            QStringList matches;
            for (auto i = cmake.entries.cbegin(); i != cmake.entries.cend(); ++i)
                if (QFileInfo(path) == QFileInfo(i.value()))
                    matches << i.key();
            if (matches.size() == 1)
                cmake.target = matches.first();
            else if (matches.size() > 1 && task != CMakeTask::Configure) {
                QInputDialog dialog(this);
                dialog.setObjectName("cmakeSelectTarget");
                dialog.setWindowTitle("选择构建目标");
                dialog.setLabelText("多个目标引用了当前工程。请选择本次打开时要使用的目标。");
                dialog.setComboBoxItems(matches);
                dialog.setOkButtonText("确定");
                dialog.setCancelButtonText("取消");
                bool accepted = dialog.exec();
                if (!projectOpen || cmake.task != task)
                    return true;
                if (!accepted) {
                    cmake.task = CMakeTask::Idle;
                    debugActions(true);
                    showInfo("已取消选择目标。", true);
                    return true;
                }
                cmake.target = dialog.textValue();
                cmake.explicitTarget = true;
            } else if (matches.size() > 1)
                showInfo("当前工程有多个目标，请在“构建设置和目标”中选择。", true);
        }
        if (task != CMakeTask::Configure) {
            cmakeBuild();
            return true;
        }
    } else if (success && task == CMakeTask::Run) {
        // CMake can regenerate during a build. Reject paths from another
        // target, configuration or project even if the executable exists.
        auto expected = "ECC_TARGET=" + cmake.target + " " + cmake.config + " ";
        bool selected = false;
        Str output;
        for (auto &raw : log->toPlainText().mid(cmake.outputStart).split('\n')) {
            auto line = raw.trimmed();
            if (line.startsWith("ECC_TARGET="))
                selected = line.startsWith(expected) &&
                           QFileInfo(cmakeReportedPath(line.mid(expected.size()))) == QFileInfo(path);
            else if (selected && line.startsWith("ECC_RUN=")) {
                output = cmakeReportedPath(line.mid(8));
                selected = false;
            }
        }
        if (!QFileInfo(output).isFile() || !QFileInfo(output).isExecutable()) {
            showError("CMake 未返回当前工程、目标和配置对应的程序路径。");
            cmake.task = CMakeTask::Idle;
            debugActions(true);
            return true;
        }
        launching = true;
        executable = output;
        process.setWorkingDirectory(QFileInfo(path).absolutePath());
        if (cmake.config != "Debug")
            showInfo("当前配置没有启用易语言断点和单步。", true);
    } else if (!success && !stopping) {
        showInfo("CMake " +
                     Str(cmake.configuring          ? "配置"
                         : task == CMakeTask::Check ? "检查"
                                                    : "构建") +
                     "失败。",
                 true);
    }
    cmake.task = CMakeTask::Idle;
    cmake.configuring = false;
    return false;
}
} // namespace e::ide
