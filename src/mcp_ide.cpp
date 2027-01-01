#include "workbench.hpp"
#include "mcp_common.hpp"

namespace e::ide {
namespace {
Str entryPath(const Str &path) {
    return path.isEmpty() ? Str{} : QFileInfo(path).absoluteFilePath();
}
Json coordinates(const QTextDocument *doc, int pos) {
    auto block = doc->findBlock(pos);
    return {{"line", block.blockNumber() + 1}, {"column", pos - block.position() + 1}};
}
Str diskVersion(const Str &file) {
    QFileInfo info(file);
    require(!info.isSymLink(), "共享工程包含符号链接 " + file);
    return info.exists() ? mcp::version(readFile(file)) : Str{};
}
} // namespace

// The IDE never executes a tool-supplied command or opens a supplied disk
// path. It only exposes its own buffers to a local client of the same user.
class McpBridge final : public QObject {
    Workbench &w;
    QLocalServer listener;
    Str session = QUuid::createUuid().toString(QUuid::Id128);
    QMap<Str, Str> baseline;
    bool busy() const {
        return w.launching || w.cmake.task != Workbench::CMakeTask::Idle ||
               w.process.state() != QProcess::NotRunning;
    }
    Str revision() const { return session + "-" + Str::number(w.revision) + (w.modified ? "m" : ""); }
    Json state() const {
        const auto file = w.currentFile();
        Json result{{"name", w.project.index["名称"]},
                    {"entry", entryPath(w.path)},
                    {"file", file},
                    {"target", w.buildTarget.name()},
                    {"modified", w.modified},
                    {"revision", revision()},
                    {"writable", writable},
                    {"busy", busy()},
                    {"canSave", writable && (w.canSaveSingleSource() ||
                                             w.path.endsWith(".eproj", Qt::CaseInsensitive))}};
        if (auto page = w.editors.value(file)) {
            auto c = page->textEdit()->textCursor();
            auto text = c.selectedText().replace(QChar::ParagraphSeparator, '\n');
            result["cursor"] = coordinates(c.document(), c.position());
            result["selection"] = Json{{"start", coordinates(c.document(), c.selectionStart())},
                                       {"end", coordinates(c.document(), c.selectionEnd())},
                                       {"text", text.left(8192)},
                                       {"truncated", text.size() > 8192}};
            result["unit"] = page->currentUnit();
            result["mode"] = page->currentIndex() ? "source" : "table";
        } else if (auto form = w.designers.value(file)) {
            result["mode"] = "form";
            result["control"] = form->selected().value("名称");
        } else if (w.libraryPages.contains(file))
            result["mode"] = "library";
        return result;
    }
    QMap<Str, Str> diskFiles() const {
        QMap<Str, Str> files;
        if (w.path.isEmpty())
            return files;
        const auto path = entryPath(w.path);
        files[path] = diskVersion(path);
        if (w.path.endsWith(".eproj", Qt::CaseInsensitive)) {
            const auto root = QFileInfo(path).dir();
            for (auto it = w.project.files.constBegin(); it != w.project.files.constEnd(); ++it) {
                auto file = root.filePath(it.key());
                files[file] = diskVersion(file);
            }
        }
        return files;
    }
    Json handle(const Json &request) {
        require(w.projectOpen && w.mcpBridge == this, "工程已停止共享");
        const auto action = request["action"].toString();
        auto args = request["args"].toObject();
        if (action == "state")
            return state();
        // Neither a cursor query nor reading one page should serialize a
        // project full of pictures, sounds and other embedded resources.
        if (action == "project") {
            Json result = mcp::overview(w.project, writable);
            result["project"] = "@ide";
            result["target"] = w.buildTarget.name();
            result["editor"] = state();
            result["revision"] = revision();
            return result;
        }
        if (action == "read") {
            auto file = mcp::member(w.project, args, {{"file", w.currentFile()}}, true);
            w.sync(false, file);
            auto result = mcp::readSource(w.project, file, args, session);
            result["revision"] = revision();
            result["writable"] = writable && w.project.editableSources().contains(file);
            return result;
        }
        if (action == "owns") {
            const auto path = request["path"].toString();
            if (w.path.isEmpty() || !QDir::isAbsolutePath(path))
                return {{"shared", false}};
            const QFileInfo entry(w.path), source(path);
            if (entry == source)
                return {{"shared", true}};
            if (w.path.endsWith(".eproj", Qt::CaseInsensitive))
                for (const auto &file : w.project.editableSources())
                    if (QFileInfo(entry.dir(), file) == source)
                        return {{"shared", true}};
            return {{"shared", false}};
        }
        if (action == "output")
            return {{"text", w.log->toPlainText().right(32768)}, {"revision", revision()}};
        if (action == "snapshot") {
            // Reading an unfinished statement must not trigger Enter, format
            // the row or disturb the user's selection.
            Json result{{"state", state()}};
            if (request["known"].toString() != revision()) {
                w.sync(false);
                result["snapshot"] = mcp::pack(w.project);
            }
            return result;
        }
        require(!QApplication::activeModalWidget(), "IDE 正在显示对话框，请关闭后重试");
        require(action == "navigate" || action == "save" || action == "edit", "无效的 IDE 请求");
        if (action != "navigate") {
            require(writable, "IDE 只读共享，请在工具菜单允许修改");
            require(!busy(), "编译或运行期间不能远程修改工程");
        }
        if (action == "save") {
            require(w.canSaveSingleSource() || w.path.endsWith(".eproj", Qt::CaseInsensitive),
                    "请先在 IDE 中另存为 .eproj 或 .ecc");
            require(!args.value("revision").toString().isEmpty() && args["revision"] == revision(),
                    "工程已变化，请重新获取工程版本");
            w.sync();
            require(args["revision"] == revision(), "提交当前编辑后工程已变化，请重新读取");
            const auto current = diskFiles();
            for (auto it = current.constBegin(); it != current.constEnd(); ++it)
                require(baseline.value(it.key()) == it.value(), "磁盘文件已变化，未保存 " + it.key());
            if (w.modified)
                require(w.save(false), "未保存工程");
            return {{"saved", true}, {"entry", entryPath(w.path)}, {"revision", revision()}};
        }
        const auto file = args["file"].toString(w.currentFile());
        require(w.project.editableSources().contains(file), "请选择共享工程内的源码文件");
        w.sync(false, file);
        const auto data = w.project.files.value(file);
        const auto text = mcp::sourceText(data);
        if (action == "navigate") {
            int start = mcp::position(text, args["line"].toInt(), args["column"].toInt(1));
            int length = args["length"].toInt();
            require(length >= 0 && length <= text.size() - start &&
                        (start + length == text.size() || !text.at(start + length).isLowSurrogate()),
                    "选区超出范围或截断字符");
            w.rememberPosition();
            w.activate(file);
            auto page = w.editors.value(file);
            require(page && page->source() == text, "编辑内容已变化，请重试");
            page->selectRange(start, length);
            return state();
        }
        auto edit = mcp::replacement(session, file, data, args);
        const bool changed = text.mid(edit.start, edit.length) != edit.replacement;
        if (changed) {
            w.activate(file);
            auto page = w.editors.value(file);
            require(page && !page->textEdit()->isReadOnly(), "此页不可编辑");
            page->commit();
            require(page->source() == text, "当前行已发生变化，请重新读取");
            QTextCursor c(page->textEdit()->document());
            c.setPosition(edit.start);
            c.setPosition(edit.start + edit.length, QTextCursor::KeepAnchor);
            c.beginEditBlock();
            c.insertText(edit.replacement);
            c.endEditBlock();
            page->selectRange(edit.start, edit.replacement.size());
            w.project.files[file] = mcp::applyEdit(data, edit);
            w.sync(false, file);
        }
        return {{"saved", false},
                {"changed", changed},
                {"file", file},
                {"version", mcp::sourceVersion(session, file, w.project.files.value(file))},
                {"revision", revision()}};
    }
    void receive(QLocalSocket *peer) {
        if (peer->property("replied").toBool())
            return;
        if (peer->bytesAvailable() > mcp::requestLimit) {
            peer->abort();
            return;
        }
        if (!peer->canReadLine())
            return;
        peer->setProperty("replied", true);
        Bytes response;
        try {
            response = mcp::compact(handle(json(peer->readLine())));
            require(response.size() < mcp::snapshotLimit, "IDE 工程快照过大，请使用磁盘路径");
        } catch (const std::exception &e) {
            response = mcp::compact({{"error", Str::fromUtf8(e.what())}});
        }
        peer->write(response + '\n');
        peer->disconnectFromServer();
    }

public:
    const Str name;
    const bool writable;
    McpBridge(Workbench &window, const Str &connection, bool allowWrite)
        : QObject(&window), w(window), name(connection), writable(allowWrite) {
        auto endpoint = mcp::channel(name);
        if (writable)
            baseline = diskFiles();
        // Some operating systems permit multiple listeners on a pipe name.
        QLocalSocket probe;
        probe.connectToServer(endpoint);
        require(!probe.waitForConnected(250), "MCP 连接名正被其他窗口使用，请换一个名称");
        listener.setSocketOptions(QLocalServer::UserAccessOption);
        require(listener.listen(endpoint), "无法建立 MCP 连接 " + listener.errorString());
        connect(&listener, &QLocalServer::newConnection, this, [this] {
            while (auto peer = listener.nextPendingConnection()) {
                peer->setReadBufferSize(mcp::requestLimit + 1);
                connect(peer, &QLocalSocket::disconnected, peer, &QObject::deleteLater);
                connect(peer, &QLocalSocket::readyRead, this, [this, peer] { receive(peer); });
                QTimer::singleShot(30000, peer, [peer] {
                    peer->abort();
                    peer->deleteLater();
                });
                receive(peer);
            }
        });
    }
    void recordSave() {
        // Use the bytes that were actually saved. Re-reading here would let
        // a concurrent external change silently become the next baseline.
        if (!writable)
            return;
        baseline.clear();
        const auto path = entryPath(w.path);
        if (w.canSaveSingleSource())
            baseline[path] = mcp::version(w.project.files.first());
        else {
            baseline[path] = mcp::version(projectText(w.project.index));
            auto root = QFileInfo(path).dir();
            for (auto it = w.project.files.constBegin(); it != w.project.files.constEnd(); ++it)
                baseline[root.filePath(it.key())] = mcp::version(it.value());
        }
    }
};
void Workbench::stopMcp() {
    if (!mcpBridge)
        return;
    delete mcpBridge;
    mcpBridge = nullptr;
    if (auto button = findChild<QToolButton *>("mcpIndicator"))
        button->hide();
    findChild<QAction *>("mcpConnection")->setText("MCP 连接...");
    statusBar()->showMessage("已停止 MCP 共享", 3000);
}
void Workbench::shareMcp(const Str &name, bool writable) {
    require(projectOpen, "请先打开要共享的工程");
    if (mcpBridge && mcpBridge->name == name) {
        if (mcpBridge->writable == writable)
            return;
        stopMcp();
    }
    auto bridge = new McpBridge(*this, name, writable);
    stopMcp();
    mcpBridge = bridge;
    auto action = findChild<QAction *>("mcpConnection");
    action->setText(writable ? "MCP 连接（可编辑）..." : "MCP 连接（只读）...");
    auto button = findChild<QToolButton *>("mcpIndicator");
    if (!button) {
        button = new QToolButton(statusBar());
        button->setObjectName("mcpIndicator");
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        connect(button, &QToolButton::clicked, action, &QAction::trigger);
        statusBar()->insertPermanentWidget(0, button);
    }
    button->setText(writable ? "MCP 可编辑" : "MCP 只读");
    button->setToolTip("正在共享此工程    " + name + "\n单击更改权限或停止共享");
    button->show();
    statusBar()->showMessage("正在共享本工程    MCP " + name + (writable ? "    可编辑" : "    只读"),
                             6000);
}
void Workbench::mcpSaved() {
    if (mcpBridge)
        mcpBridge->recordSave();
}

void Workbench::mcpSettings() {
    QDialog dialog(this);
    dialog.setObjectName("mcpSettings");
    dialog.setWindowTitle("MCP 连接");
    auto layout = new QVBoxLayout(&dialog);
    auto form = new QFormLayout;
    auto connection = new QLineEdit(mcpBridge ? mcpBridge->name : "default");
    connection->setObjectName("mcpName");
    connection->setMaxLength(40);
    form->addRow("连接名称(&N)", connection);
    layout->addLayout(form);
    auto edit = new QCheckBox("允许客户端修改源码和保存工程(&W)");
    edit->setObjectName("mcpWrite");
    edit->setChecked(mcpBridge && mcpBridge->writable);
    layout->addWidget(edit);
    auto description = new QLabel(
        "本机同一用户可以通过 @ide 访问当前工程、未保存的内容、选区和输出。关闭工程即停止共享。");
    description->setWordWrap(true);
    layout->addWidget(description);
    auto group = new QGroupBox("客户端配置");
    auto options = new QVBoxLayout(group);
    auto format = new QComboBox;
    format->addItems({"Codex (TOML)", "通用 (JSON)"});
    auto disk = new QCheckBox("同时访问工程所在目录(&D)");
    disk->setEnabled(!path.isEmpty());
    auto build = new QCheckBox("允许生成编译产物(&B)");
    build->setEnabled(false);
    auto row = new QHBoxLayout;
    row->addWidget(format);
    row->addWidget(disk);
    row->addWidget(build);
    options->addLayout(row);
    auto preview = new QPlainTextEdit;
    preview->setObjectName("mcpConfig");
    preview->setReadOnly(true);
    preview->setMinimumHeight(8 * preview->fontMetrics().lineSpacing());
    options->addWidget(preview);
    auto note = new QLabel;
    note->setWordWrap(true);
    options->addWidget(note);
    layout->addWidget(group);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto apply = buttons->button(QDialogButtonBox::Ok);
    apply->setText(mcpBridge ? "应用" : "开启共享");
    auto copy = buttons->addButton("复制配置(&C)", QDialogButtonBox::ActionRole);
    if (mcpBridge) {
        auto stop = buttons->addButton("停止共享(&S)", QDialogButtonBox::DestructiveRole);
        connect(stop, &QPushButton::clicked, &dialog, [&] {
            stopMcp();
            dialog.reject();
        });
    }
    layout->addWidget(buttons);
    Str command = QCoreApplication::applicationDirPath() + "/ecc";
#ifdef Q_OS_WIN
    command += ".exe";
#endif
    command = QDir::toNativeSeparators(command);
    auto update = [&] {
        const auto name = connection->text();
        const bool valid = connection->hasAcceptableInput();
        apply->setEnabled(valid);
        copy->setEnabled(valid);
        build->setEnabled(disk->isChecked());
        if (!valid) {
            preview->clear();
            note->setText("名称请用 1 到 40 个汉字、字母、数字、短横线或下划线，不能以 -- 开头。");
            return;
        }
        List args{"mcp", "--ide", name};
        if (edit->isChecked())
            args << "--write";
        if (disk->isChecked()) {
            args << "--root" << QDir::toNativeSeparators(QFileInfo(path).absolutePath());
            if (build->isChecked())
                args << "--build";
        }
        if (format->currentIndex() == 0) {
            auto quoted = QJsonDocument(List{command}).toJson(QJsonDocument::Compact);
            preview->setPlainText(
                "[mcp_servers.eyuyan]\ncommand = " + Str::fromUtf8(quoted.mid(1, quoted.size() - 2)) +
                "\nargs = " + Str::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)));
        } else {
            Json server{{"command", command}, {"args", args}};
            preview->setPlainText(Str::fromUtf8(dump({{"mcpServers", Json{{"eyuyan", server}}}})));
        }
        note->setText(
            disk->isChecked()
                ? (edit->isChecked()
                       ? "注意，磁盘工程的修改直接写入文件，停止 IDE 共享不会撤销客户端的目录权限。"
                       : "停止 IDE 共享后，客户端仍能访问已配置的工程目录。")
                : "把配置复制到客户端并重启连接。此配置仅访问共享的 IDE 窗口。");
    };
    connection->setValidator(new QRegularExpressionValidator(mcp::connectionName(), connection));
    connect(connection, &QLineEdit::textChanged, &dialog, update);
    connect(format, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, update);
    for (auto option : {edit, disk, build})
        connect(option, &QCheckBox::toggled, &dialog, update);
    connect(copy, &QPushButton::clicked, &dialog, [&] {
        QGuiApplication::clipboard()->setText(preview->toPlainText());
        note->setText("已复制客户端配置。");
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    update();
    dialog.resize(540, dialog.sizeHint().height());
    if (dialog.exec() == QDialog::Accepted)
        shareMcp(connection->text(), edit->isChecked());
}
} // namespace e::ide
