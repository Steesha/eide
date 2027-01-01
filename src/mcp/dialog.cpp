#include "workbench.hpp"
#include "mcp/client_config.hpp"
#include "mcp/sharing.hpp"

// The workbench is a static library. Register its embedded help once.
static QString mcpGuide() {
    Q_INIT_RESOURCE(mcp_help);
    return e::utf8(e::readFile(":/help/MCP.md"));
}

namespace e::ide {
void Workbench::mcpHelp() {
    static const auto guide = mcpGuide();
    QDialog dialog(this);
    dialog.setObjectName("mcpGuide");
    dialog.setWindowTitle("MCP 使用说明");
    auto layout = new QVBoxLayout(&dialog);
    auto text = new QTextBrowser;
    text->setOpenExternalLinks(true);
    text->setMarkdown(guide);
    text->document()->setDocumentMargin(14);
    for (auto block = text->document()->begin(); block.isValid(); block = block.next()) {
        QTextCursor cursor(block);
        auto style = cursor.blockFormat();
        style.setLineHeight(4, QTextBlockFormat::LineDistanceHeight);
        if (style.headingLevel()) {
            style.setTopMargin(block.blockNumber() ? 14 : 0);
            style.setBottomMargin(6);
        } else if (!cursor.currentTable()) {
            style.setBottomMargin(5);
        }
        cursor.setBlockFormat(style);
    }
    layout->addWidget(text);
    auto close = new QDialogButtonBox(QDialogButtonBox::Close);
    close->button(QDialogButtonBox::Close)->setText("关闭");
    connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(close);
    dialog.resize(690, 520);
    dialog.exec();
}

namespace {
class ConnectionDialog final : public QDialog {
    const Str project;
    mcp::HttpEndpoint endpoint;
    QRadioButton *http = new QRadioButton("本机 HTTP 地址（只读）");
    QLineEdit *name = new QLineEdit;
    QSpinBox *port = new QSpinBox;
    QGroupBox *rights = new QGroupBox("stdio 权限");
    QGroupBox *address = new QGroupBox("本机服务地址");
    QLineEdit *url = new QLineEdit;
    QCheckBox *edit = new QCheckBox("允许修改源码和保存工程(&W)");
    QCheckBox *disk = new QCheckBox("同时访问工程所在目录(&D)");
    QCheckBox *build = new QCheckBox("允许生成编译产物(&B)");
    QCheckBox *remember = new QCheckBox("下次打开此工程时自动开启只读共享(&R)");
    QComboBox *format = new QComboBox;
    QPlainTextEdit *preview = new QPlainTextEdit;
    QLabel *guide = new QLabel;
    QLabel *note = new QLabel;
    QDialogButtonBox *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Help);
    QPushButton *apply = buttons->button(QDialogButtonBox::Ok);
    QPushButton *copy = buttons->addButton("复制配置(&C)", QDialogButtonBox::ActionRole);
    QPushButton *copyAddress = new QPushButton("开启并复制地址");
    std::function<void(const Sharing &)> start;

    mcp::ClientConfig config() const {
        mcp::ClientConfig client;
        if (http->isChecked())
            client.url = endpoint.url();
        else {
            client.name = name->text();
            client.command = mcp::executable();
            client.write = edit->isChecked();
            if (disk->isChecked()) {
                client.root = QDir::toNativeSeparators(QFileInfo(project).absolutePath());
                client.build = build->isChecked();
            }
        }
        return client;
    }
    void refresh() {
        const bool network = http->isChecked();
        rights->setVisible(!network);
        address->setVisible(network);
        name->setEnabled(!network);
        port->setEnabled(network);
        copyAddress->setEnabled(network);
        edit->setEnabled(!network);
        disk->setEnabled(!network && !project.isEmpty());
        build->setEnabled(!network && disk->isChecked());
        remember->setEnabled(!project.isEmpty() && (network || !edit->isChecked()));
        const bool valid = network || name->hasAcceptableInput();
        apply->setEnabled(valid);
        copy->setEnabled(valid);
        if (!valid) {
            preview->clear();
            guide->setText("名称请用 1 到 40 个汉字、字母、数字、短横线或下划线，不能以 -- 开头。");
            return;
        }
        endpoint.port = port->value();
        url->setText(network ? endpoint.url() : Str{});
        const auto &preset = mcp::presets()[format->currentIndex()];
        preview->setPlainText(config().render(preset.client));
        guide->setText(preset.help);
#ifdef Q_OS_WIN
        if (preset.client == mcp::Client::ClaudeCode || preset.client == mcp::Client::CodexCLI)
            guide->setText("请使用 PowerShell。" + preset.help);
#endif
        if (network)
            note->setText(
                "只监听 127.0.0.1。完整地址含访问凭据，请仅交给本机可信客户端。停止共享后地址失效。");
        else if (disk->isChecked())
            note->setText(edit->isChecked()
                              ? "磁盘修改直接写入文件。停止 IDE 共享不会撤销客户端的目录权限。"
                              : "停止 IDE 共享后，客户端仍能访问所选工程目录。");
        else
            note->setText("客户端按需启动 ecc。只有共享窗口能提供 @ide 的未保存源码、选区和输出。");
    }

    void addOptions(QVBoxLayout *layout, const Sharing &share) {
        auto methods = new QGridLayout;
        auto local = new QRadioButton("由客户端启动（stdio）");
        http->setObjectName("mcpHttp");
        name->setObjectName("mcpName");
        name->setMaxLength(40);
        name->setValidator(new QRegularExpressionValidator(mcp::connectionName(), name));
        name->setText(share.name);
        port->setObjectName("mcpPort");
        port->setRange(1024, 65535);
        port->setValue(endpoint.port);
        copyAddress->setObjectName("mcpCopyAddress");
        methods->addWidget(local, 0, 0);
        methods->addWidget(new QLabel("连接名"), 0, 1);
        methods->addWidget(name, 0, 2, 1, 2);
        methods->addWidget(http, 1, 0);
        methods->addWidget(new QLabel("端口"), 1, 1);
        methods->addWidget(port, 1, 2);
        methods->addWidget(copyAddress, 1, 3);
        methods->setColumnStretch(2, 1);
        layout->addLayout(methods);
        (share.http ? http : local)->setChecked(true);
        edit->setObjectName("mcpWrite");
        disk->setObjectName("mcpDisk");
        build->setObjectName("mcpBuild");
        remember->setObjectName("mcpRemember");
        edit->setChecked(share.writable);
        remember->setChecked(share.remember);
        layout->addWidget(remember);
        auto row = new QHBoxLayout(rights);
        row->addWidget(edit);
        row->addWidget(disk);
        row->addWidget(build);
        layout->addWidget(rights);
        auto urlLayout = new QHBoxLayout(address);
        url->setObjectName("mcpUrl");
        url->setReadOnly(true);
        urlLayout->addWidget(url);
        layout->addWidget(address);
    }
    void addPreview(QVBoxLayout *layout) {
        auto row = new QHBoxLayout;
        row->addWidget(new QLabel("客户端配置"));
        format->setObjectName("mcpPreset");
        for (const auto &item : mcp::presets())
            format->addItem(item.label, item.id);
        format->setCurrentIndex(format->findData("json"));
        row->addWidget(format);
        row->addStretch();
        layout->addLayout(row);
        guide->setWordWrap(true);
        layout->addWidget(guide);
        preview->setObjectName("mcpConfig");
        preview->setReadOnly(true);
        preview->setMinimumHeight(8 * preview->fontMetrics().lineSpacing());
        layout->addWidget(preview, 1);
        note->setWordWrap(true);
        note->setTextFormat(Qt::PlainText);
        note->setObjectName("mcpNotice");
        layout->addWidget(note);
        layout->addWidget(buttons);
    }

public:
    ConnectionDialog(QWidget *parent, const Str &file, const Sharing &share, bool active,
                     std::function<void(const Sharing &)> onStart, const std::function<void()> &onStop,
                     const std::function<void()> &help)
        : QDialog(parent), project(file), endpoint(share.http.value_or(mcp::HttpEndpoint{})),
          start(std::move(onStart)) {
        setObjectName("mcpSettings");
        setWindowTitle("MCP 连接");
        if (!share.http)
            endpoint.token = QUuid::createUuid().toString(QUuid::Id128);
        auto layout = new QVBoxLayout(this);
        addOptions(layout, share);
        addPreview(layout);
        apply->setText(active ? "应用" : "开启共享");
        buttons->button(QDialogButtonBox::Help)->setText("使用说明");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        if (active || share.remember) {
            auto stop = buttons->addButton("停止共享(&S)", QDialogButtonBox::DestructiveRole);
            stop->setObjectName("mcpStop");
            connect(stop, &QPushButton::clicked, this, [this, onStop] {
                try {
                    onStop();
                    reject();
                } catch (const Error &error) {
                    note->setText(error.message);
                }
            });
        }
        connect(http, &QRadioButton::toggled, this, &ConnectionDialog::refresh);
        connect(name, &QLineEdit::textChanged, this, &ConnectionDialog::refresh);
        connect(port, qOverload<int>(&QSpinBox::valueChanged), this, &ConnectionDialog::refresh);
        connect(format, qOverload<int>(&QComboBox::currentIndexChanged), this, &ConnectionDialog::refresh);
        for (auto option : {edit, disk, build})
            connect(option, &QCheckBox::toggled, this, &ConnectionDialog::refresh);
        connect(copy, &QPushButton::clicked, this, [this] {
            QGuiApplication::clipboard()->setText(preview->toPlainText());
            note->setText("已复制配置。请确认开启共享，再从客户端连接。");
        });
        connect(copyAddress, &QPushButton::clicked, this, [this] {
            accept();
            if (result() == QDialog::Accepted)
                QGuiApplication::clipboard()->setText(endpoint.url());
        });
        connect(buttons, &QDialogButtonBox::helpRequested, this, help);
        connect(buttons, &QDialogButtonBox::accepted, this, &ConnectionDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        refresh();
        resize(620, sizeHint().height());
    }

    void accept() override {
        if (!apply->isEnabled())
            return;
        Sharing share;
        if (http->isChecked())
            share.http = endpoint;
        else {
            share.name = name->text();
            share.writable = edit->isChecked();
        }
        share.remember = remember->isEnabled() && remember->isChecked();
        try {
            start(share);
            QDialog::accept();
        } catch (const Error &error) {
            note->setText(error.message);
        }
    }
};
} // namespace

void Workbench::mcpSettings() {
    ConnectionDialog dialog(
        this, path, activeMcp(), mcpBridge != nullptr,
        [this](const Sharing &share) {
            configureMcp(share);
            share.save(path);
        },
        [this] {
            stopMcp();
            Sharing{}.save(path);
        },
        [this] { mcpHelp(); });
    dialog.exec();
}
} // namespace e::ide
