#include "workbench.hpp"
#include "libs/drawing.hpp"
#include "libs/images.hpp"
#include <QtEndian>

namespace e::ide {
void Workbench::chooseResource(const Str &key) {
    auto d = designer();
    if (!d)
        return;
    const bool sound = key.endsWith("声音"), group = key.endsWith("图片组");
    const auto value = d->selected()[key].toString();
    QDialog dialog(this);
    dialog.setWindowTitle("设置" + key);
    dialog.resize(480, 316);
    auto layout = new QVBoxLayout(&dialog);
    auto columns = new QHBoxLayout;
    auto items = new QListWidget;
    items->setObjectName("assetList");
    items->setMinimumWidth(164);
    auto example = new QLabel;
    example->setObjectName("assetPreview");
    example->setMinimumSize(192, 160);
    example->setAlignment(Qt::AlignCenter);
    example->setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));
    example->setTextFormat(Qt::PlainText);
    example->setWordWrap(true);
    columns->addWidget(items, 2);
    columns->addWidget(example, 3);
    layout->addLayout(columns, 1);
    auto status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);
    auto controls = new QDialogButtonBox;
    auto browse = controls->addButton("从文件添加...", QDialogButtonBox::ActionRole);
    auto accept = controls->addButton("确定", QDialogButtonBox::AcceptRole);
    accept->setDefault(true);
    controls->addButton("取消", QDialogButtonBox::RejectRole);
    layout->addWidget(controls);
    connect(controls, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(controls, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    QMap<Str, Bytes> pending;
    auto add = [&](const Str &file) {
        auto entry =
            new QListWidgetItem(file.isEmpty() ? Str("（无）") : QFileInfo(file).fileName(), items);
        entry->setData(Qt::UserRole, file);
        entry->setToolTip(file);
    };
    add({});
    for (auto &file : project.paths("资源")) {
        auto ext = QFileInfo(file).suffix().toLower();
        bool matches =
            sound   ? QStringList{"wav", "mp3", "mid", "midi"}.contains(ext)
            : group ? ext == "eimg"
                    : QStringList{"bmp", "png", "gif", "jpg", "jpeg", "ico", "cur", "webp"}.contains(ext);
        if (matches || file == value)
            add(file);
    }
    connect(items, &QListWidget::currentItemChanged, &dialog, [&](QListWidgetItem *item) {
        if (!item)
            return;
        auto name = item->data(Qt::UserRole).toString();
        auto data = pending.value(name, project.files.value(name));
        status->setText(name.isEmpty() ? Str("清除当前属性")
                                       : name + "    " + QString::number(data.size()) + " 字节");
        example->clear();
        accept->setEnabled(true);
        if (name.isEmpty()) {
            example->setText("无");
            return;
        }
        if (sound) {
            example->setText(QFileInfo(name).fileName());
            return;
        }
        QPixmap preview;
        if (group) {
            auto icons = rt::imageList(data);
            if (!icons.isEmpty()) {
                preview = QPixmap(184, 152);
                preview.fill(Qt::white);
                QPainter p(&preview);
                for (int i = 0; i < icons.size() && i < 30; ++i)
                    p.drawPixmap(2 + i % 6 * 30, 2 + i / 6 * 30,
                                 icons.at(i).scaled(27, 27, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                status->setText(status->text() + "    " + Str::number(icons.size()) + " 幅");
            }
        } else {
            auto image = rt::decodeImage(data);
            if (!image.isNull()) {
                status->setText(status->text() + Str("    %1 × %2").arg(image.width()).arg(image.height()));
                if (image.width() > 220 || image.height() > 210)
                    image = image.scaled(220, 210, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                preview = QPixmap::fromImage(image);
            }
        }
        if (preview.isNull()) {
            example->setText("无法预览该资源");
            if (pending.contains(name) && !group)
                accept->setEnabled(false);
        } else
            example->setPixmap(preview);
    });
    connect(items, &QListWidget::itemDoubleClicked, &dialog, [&] {
        if (accept->isEnabled())
            dialog.accept();
    });
    connect(browse, &QPushButton::clicked, &dialog, [&] {
        guarded([&] {
            auto filename = QFileDialog::getOpenFileName(
                &dialog, "选取" + key, {},
                sound   ? "声音文件 (*.wav *.mid *.midi *.mp3)"
                : group ? "易图片组 (*.eimg)"
                        : "图片文件 (*.bmp *.png *.jpg *.jpeg *.gif *.ico *.cur *.webp)");
            if (filename.isEmpty())
                return;
            auto data = readFile(filename);
            require(!data.isEmpty(), "资源不能为空");
            auto info = QFileInfo(filename);
            auto file = project.uniquePath("资源", safeName(info.completeBaseName()),
                                           "." + safeName(info.suffix().toLower()));
            for (int i = 1; i < items->count(); ++i) {
                auto ref = items->item(i)->data(Qt::UserRole).toString();
                if (project.files.value(ref) == data || pending.value(ref) == data) {
                    items->setCurrentRow(i);
                    return;
                }
            }
            if (pending.contains(file)) {
                for (int i = 2; pending.contains(file); ++i)
                    file = project.uniquePath("资源", safeName(info.completeBaseName()) + Str::number(i),
                                              "." + safeName(info.suffix().toLower()));
            }
            pending.insert(file, data);
            add(file);
            items->setCurrentRow(items->count() - 1);
        });
    });
    for (int i = 0; i < items->count(); ++i)
        if (items->item(i)->data(Qt::UserRole).toString() == value) {
            items->setCurrentRow(i);
            break;
        }
    if (items->currentRow() < 0)
        items->setCurrentRow(0);
    if (dialog.exec() != QDialog::Accepted || !items->currentItem())
        return;
    auto ref = items->currentItem()->data(Qt::UserRole).toString();
    if (ref == value)
        return;
    if (pending.contains(ref))
        project.add("资源", ref, pending.value(ref));
    d->setPropertyValue(key, ref);
    refreshIndex();
}

void Workbench::chooseFont() {
    auto d = designer();
    if (!d)
        return;
    auto bytes = Bytes::fromHex(d->selected()["字体数据"].toString().toLatin1());
    auto initial = rt::logFont(bytes, d->font());
    if (initial.pixelSize() > 0)
        initial.setPointSize(qMax(1, qRound(initial.pixelSize() * 72. / 96.)));
    QFontDialog dialog(initial, this);
    dialog.setWindowTitle("设置字体");
    dialog.setOption(QFontDialog::DontUseNativeDialog);
    if (dialog.exec() != QDialog::Accepted)
        return;
    auto font = dialog.selectedFont();
    if (bytes.size() != 60) {
        bytes = Bytes(60, 0);
        bytes[23] = char(134);
    }
    auto name = toGb(font.family());
    require(name.size() <= 31, "该字体名称超过原版字体属性的 31 字节限制");
    qToLittleEndian<qint32>(-qRound(qMax(1, font.pointSize()) * 96. / 72.), bytes.data());
    qToLittleEndian<qint32>(font.bold() ? 700 : 400, bytes.data() + 16);
    bytes[20] = char(font.italic());
    bytes[21] = char(font.underline());
    bytes[22] = char(font.strikeOut());
    bytes.replace(28, 32, name.leftJustified(32, 0));
    d->setPropertyValue("字体数据", QString::fromLatin1(bytes.toHex()));
}
} // namespace e::ide
