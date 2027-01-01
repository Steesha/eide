#include "office.hpp"
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <cmath>

namespace e::office {
QString colorName(int bgr) {
    return QColor(bgr & 255, (bgr >> 8) & 255, (bgr >> 16) & 255).name().mid(1).toUpper();
}
int colorValue(QString rgb) {
    QColor color("#" + rgb.right(6));
    return color.isValid() ? (color.red() | (color.green() << 8) | (color.blue() << 16)) : 0;
}
QString extension(const QString &file) {
    return QFileInfo(file).suffix().toLower();
}
bool readLocal(const QString &file, QByteArray &data) {
    if (!localDocumentPath(file))
        return false;
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly) || input.size() > maxPartBytes)
        return false;
    data = input.read(maxPartBytes + 1);
    return data.size() <= maxPartBytes && input.error() == QFile::NoError;
}
bool saveLocal(const QString &file, const QByteArray &data) {
    if (data.size() > maxPartBytes || !localDocumentPath(file))
        return false;
    QSaveFile output(file);
    return output.open(QIODevice::WriteOnly) && output.write(data) == data.size() && output.commit();
}
bool readText(const QString &file, QString &value) {
    QByteArray data;
    if (!readLocal(file, data))
        return false;
    auto codec = QTextCodec::codecForName(QString::fromUtf8(data).toUtf8() == data ? "UTF-8" : "GB18030");
    value = QTextCodec::codecForUtfText(data, codec)->toUnicode(data);
    return !value.contains(QChar::Null);
}
QImage raster(const QByteArray &bytes) {
    if (bytes.size() > maxPartBytes)
        return {};
    QByteArray type;
    if (bytes.startsWith("\x89PNG\r\n\x1a\n"))
        type = "png";
    else if (bytes.startsWith("\xff\xd8\xff"))
        type = "jpeg";
    else if (bytes.startsWith("BM"))
        type = "bmp";
    else if (bytes.startsWith("GIF8"))
        type = "gif";
    else
        return {};
    QBuffer input;
    input.setData(bytes);
    input.open(QIODevice::ReadOnly);
    QImageReader reader(&input, type);
    reader.setAutoDetectImageFormat(false);
    auto size = reader.size();
    if (size.isEmpty() || size.width() > 8192 || size.height() > 8192 ||
        qint64(size.width()) * size.height() > 16000000)
        return {};
    return reader.read();
}
QByteArray picture(const QString &file) {
    QByteArray data;
    if (!readLocal(file, data))
        return {};
    auto image = raster(data);
    QBuffer output;
    if (image.isNull() || !output.open(QIODevice::WriteOnly) || !image.save(&output, "PNG") ||
        output.size() > maxPartBytes)
        return {};
    return output.data();
}
Document xml(const QString &name, const Attrs &attrs) {
    Document doc;
    doc.appendChild(
        doc.createProcessingInstruction("xml", "version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\""));
    append(doc, name, attrs);
    return doc;
}
Element append(QDomNode parent, const QString &name, const Attrs &attrs) {
    if (parent.isNull())
        return {};
    auto document = parent.isDocument() ? parent.toDocument() : parent.ownerDocument();
    auto element = document.createElement(name);
    for (auto it = attrs.cbegin(); it != attrs.cend(); ++it)
        element.setAttribute(it.key(), it.value());
    parent.appendChild(element);
    return element;
}
Element child(QDomNode parent, const QString &name) {
    for (auto e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement())
        if (localName(e) == name)
            return e;
    return {};
}
Element ensure(Element parent, const QString &name) {
    auto elem = child(parent, name.section(':', -1));
    return elem.isNull() ? append(parent, name) : elem;
}
Elements children(QDomNode parent, const QString &name) {
    Elements result;
    for (auto e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement())
        if (name.isEmpty() || localName(e) == name)
            result.append(e);
    return result;
}
Elements descendants(QDomNode parent, const QString &name) {
    Elements result;
    auto visit = [&](auto &&self, QDomNode node) -> void {
        for (auto e = node.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            if (localName(e) == name)
                result.append(e);
            self(self, e);
        }
    };
    visit(visit, parent);
    return result;
}
void removeChildren(Element parent, const QString &name) {
    for (auto node : children(parent, name))
        parent.removeChild(node);
}
void setText(Element element, const QString &text) {
    while (!element.firstChild().isNull())
        element.removeChild(element.firstChild());
    element.appendChild(element.ownerDocument().createTextNode(text));
}
QString joinedText(Element node, const QString &name) {
    QString value;
    for (auto element : descendants(node, name))
        value += element.text();
    return value;
}
QRectF position(const QVariantList &args, int at) {
    auto n = [&](int i) {
        double v = args.value(at + i).toDouble();
        return std::isfinite(v) ? qBound(-100000., v, 100000.) : 0.;
    };
    return {n(0), n(1), qMax(1., n(2)), qMax(1., n(3))};
}

namespace {
const QString typesName = "[Content_Types].xml";
const QString relationshipsNs = "http://schemas.openxmlformats.org/package/2006/relationships";
const QString contentTypesNs = "http://schemas.openxmlformats.org/package/2006/content-types";
QString directory(QString path) {
    return path.left(path.lastIndexOf('/') + 1);
}
QString relationships(QString source) {
    return directory(source) + "_rels/" + source.section('/', -1) + ".rels";
}
QString resolve(QString source, QString target) {
    target = QUrl::fromPercentEncoding(target.toUtf8());
    if (target.isEmpty() || target.contains(':') || target.contains('\\') || target.startsWith("//") ||
        target.contains(QChar::Null))
        return {};
    auto path = QDir::cleanPath(target.startsWith('/') ? target.mid(1) : directory(source) + target);
    return path == ".." || path.startsWith("../") ? QString{} : path;
}
// Build the tree only after checking each token. Qt's old DOM reader can
// discard whitespace-only w:t nodes, so keep text nodes verbatim here.
bool parse(const QByteArray &data, Document &doc, int &tokens) {
    if (data.size() > maxPartBytes)
        return false;
    QXmlStreamReader xml(data);
    xml.setEntityExpansionLimit(256);
    int depth = 0;
    QDomNode cursor;
    while (!xml.atEnd()) {
        if (++tokens > 650000)
            return false;
        auto token = xml.readNext();
        switch (token) {
            case QXmlStreamReader::StartDocument:
                doc.appendChild(doc.createProcessingInstruction(
                    "xml", "version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\""));
                // QDomDocument allocates its backing tree on the first write.
                cursor = doc;
                break;
            case QXmlStreamReader::DTD:
            case QXmlStreamReader::EntityReference:
            case QXmlStreamReader::ProcessingInstruction:
                return false;
            case QXmlStreamReader::StartElement: {
                if (++depth > 96 || xml.attributes().size() > 512)
                    return false;
                auto name = xml.name().toString();
                if (name == "oleObject" || name == "OLEObject" || name == "externalReference" ||
                    name == "altChunk")
                    return false;
                auto element = append(cursor, xml.qualifiedName().toString());
                for (auto ns : xml.namespaceDeclarations()) {
                    auto key = ns.prefix().isEmpty() ? QString("xmlns") : "xmlns:" + ns.prefix().toString();
                    element.setAttribute(key, ns.namespaceUri().toString());
                }
                for (auto attr : xml.attributes()) {
                    if (++tokens > 650000)
                        return false;
                    element.setAttribute(attr.qualifiedName().toString(), attr.value().toString());
                }
                if (name == "Relationship") {
                    auto target = element.attribute("Target");
                    auto type = element.attribute("Type").toLower();
                    if (element.attribute("TargetMode").compare("External", Qt::CaseInsensitive) == 0 ||
                        resolve("root/part/file.xml", target).isEmpty() || type.contains("vbaproject") ||
                        type.endsWith("/oleobject") || type.endsWith("/externallink"))
                        return false;
                }
                auto mime = element.attribute("ContentType").toLower();
                if (mime.contains("macroenabled") || mime.contains("vba") || mime.contains("activex"))
                    return false;
                cursor = element;
                break;
            }
            case QXmlStreamReader::EndElement:
                cursor = cursor.parentNode();
                --depth;
                break;
            case QXmlStreamReader::Characters:
                if (depth > 0)
                    cursor.appendChild(doc.createTextNode(xml.text().toString()));
                break;
            default:
                break;
        }
    }
    return !xml.hasError() && depth == 0 && !doc.documentElement().isNull();
}
} // namespace

bool Package::open(const QString &file, const QString &rootName) {
    PackageParts parts;
    if (!readPackage(file, parts) || !parts.contains(typesName) || !parts.contains(rootName))
        return false;
    Package incoming;
    int tokens = 0;
    for (auto it = parts.cbegin(); it != parts.cend(); ++it) {
        auto key = it.key().toLower();
        if (key.contains("/activex/") || key.contains("/embeddings/") || key.contains("/externallinks/") ||
            key.contains("vbaproject") || key.endsWith(".vba") || key.startsWith("customui/"))
            return false;
        if (key.endsWith(".xml") || key.endsWith(".rels") || key.endsWith(".vml")) {
            Document doc;
            if (!parse(it.value(), doc, tokens))
                return false;
            incoming.docs.insert(it.key(), doc);
        } else
            incoming.blobs.insert(it.key(), it.value());
    }
    if (localName(incoming.root(typesName)) != "Types" || incoming.byType({}, "officeDocument") != rootName)
        return false;
    *this = std::move(incoming);
    return true;
}
bool Package::save(const QString &file) const {
    PackageParts parts = blobs;
    qint64 size = 0;
    for (const auto &data : blobs)
        size += data.size();
    if (docs.size() + blobs.size() > maxPackageItems)
        return false;
    int tokens = 0;
    for (auto it = docs.cbegin(); it != docs.cend(); ++it) {
        auto data = it.value().toByteArray(-1);
        size += data.size();
        if (data.size() > maxPartBytes || size > maxPackageBytes)
            return false;
        Document checked;
        if (!parse(data, checked, tokens))
            return false;
        parts[it.key()] = data;
    }
    return writePackage(file, parts);
}
void Package::init(const QString &rootName, Document doc, const QString &mime) {
    docs.clear();
    blobs.clear();
    mediaId = 0;
    auto types = xml("Types", {{"xmlns", contentTypesNs}});
    auto base = types.documentElement();
    append(base, "Default",
           {{"Extension", "rels"},
            {"ContentType", "application/vnd.openxmlformats-package.relationships+xml"}});
    append(base, "Default", {{"Extension", "xml"}, {"ContentType", "application/xml"}});
    docs.insert(typesName, types);
    put(rootName, doc, mime);
    link({}, "officeDocument", rootName);
}
void Package::put(const QString &name, Document doc, const QString &mime) {
    docs.insert(name, doc);
    if (mime.isEmpty())
        return;
    auto types = root(typesName);
    for (auto part : children(types, "Override"))
        if (part.attribute("PartName") == "/" + name) {
            part.setAttribute("ContentType", mime);
            return;
        }
    append(types, "Override", {{"PartName", "/" + name}, {"ContentType", mime}});
}
void Package::remove(const QString &name) {
    docs.remove(name);
    docs.remove(relationships(name));
    blobs.remove(name);
    auto types = root(typesName);
    for (auto part : children(types, "Override"))
        if (part.attribute("PartName") == "/" + name)
            types.removeChild(part);
}
QString Package::link(const QString &source, const QString &type, const QString &target) {
    auto name = relationships(source);
    if (!docs.contains(name))
        docs[name] = xml("Relationships", {{"xmlns", relationshipsNs}});
    auto rels = root(name);
    QSet<QString> ids;
    for (auto rel : children(rels, "Relationship")) {
        if (rel.attribute("Type") == relNs + "/" + type &&
            resolve(source, rel.attribute("Target")) == target)
            return rel.attribute("Id");
        ids.insert(rel.attribute("Id"));
    }
    int i = 1;
    while (ids.contains("rId" + QString::number(i)))
        ++i;
    auto id = "rId" + QString::number(i);
    auto parts = target.split('/');
    auto parent = directory(source).split('/', Qt::SkipEmptyParts);
    while (!parent.isEmpty() && !parts.isEmpty() && parent.first() == parts.first()) {
        parent.removeFirst();
        parts.removeFirst();
    }
    auto relative = QString("../").repeated(parent.size()) + parts.join('/');
    append(rels, "Relationship", {{"Id", id}, {"Type", relNs + "/" + type}, {"Target", relative}});
    return id;
}
QString Package::target(const QString &source, const QString &id) const {
    if (id.isEmpty())
        return {};
    for (auto rel : children(root(relationships(source)), "Relationship"))
        if (rel.attribute("Id") == id)
            return resolve(source, rel.attribute("Target"));
    return {};
}
QString Package::byType(const QString &source, const QString &type) const {
    for (auto rel : children(root(relationships(source)), "Relationship"))
        if (rel.attribute("Type").endsWith("/" + type))
            return resolve(source, rel.attribute("Target"));
    return {};
}
void Package::unlink(const QString &source, const QString &id) {
    auto rels = root(relationships(source));
    for (auto rel : children(rels, "Relationship"))
        if (rel.attribute("Id") == id)
            rels.removeChild(rel);
}
QString Package::unused(const QString &pattern) const {
    for (int i = 1; i <= maxPackageItems; ++i)
        if (!contains(pattern.arg(i)))
            return pattern.arg(i);
    return {};
}
QString Package::addPicture(const QString &source, const QString &file) {
    return embedPng(source, picture(file));
}
QString Package::embedPng(const QString &source, const QByteArray &bytes) {
    if (!bytes.startsWith("\x89PNG\r\n\x1a\n") || bytes.size() > maxPartBytes ||
        docs.size() + blobs.size() >= maxPackageItems)
        return {};
    qint64 size = bytes.size();
    for (const auto &blob : blobs)
        size += blob.size();
    if (size > maxPackageBytes)
        return {};
    auto prefix = source.section('/', 0, 0) + "/media/image";
    QString path;
    do {
        path = prefix + QString::number(++mediaId) + ".png";
    } while (contains(path));
    blobs.insert(path, bytes);
    auto types = root(typesName);
    bool found = false;
    for (auto part : children(types, "Default"))
        if (part.attribute("Extension") == "png")
            found = true;
    if (!found)
        append(types, "Default", {{"Extension", "png"}, {"ContentType", "image/png"}});
    return link(source, "image", path);
}
QImage Package::image(const QString &source, const QString &id) const {
    return raster(blobs.value(target(source, id)));
}

namespace {
bool haveGui() {
    return qobject_cast<QApplication *>(QCoreApplication::instance()) != nullptr;
}
class Preview final : public QWidget {
    std::weak_ptr<Node> subject;
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), Qt::white);
        if (auto node = subject.lock()) {
            p.setRenderHint(QPainter::Antialiasing);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            node->draw(p, rect(), node->pageIndex());
        }
    }
    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Escape) {
            close();
            return;
        }
        auto node = subject.lock();
        if (!node)
            return;
        int index = node->pageIndex();
        switch (event->key()) {
            case Qt::Key_Home:
                index = 0;
                break;
            case Qt::Key_End:
                index = node->pageCount() - 1;
                break;
            case Qt::Key_Right:
            case Qt::Key_Space:
            case Qt::Key_PageDown:
                ++index;
                break;
            case Qt::Key_Left:
            case Qt::Key_PageUp:
                --index;
                break;
            default:
                QWidget::keyPressEvent(event);
                return;
        }
        if (node->go(index))
            update();
    }
    void mousePressEvent(QMouseEvent *event) override {
        auto node = subject.lock();
        if (!node || node->kind != Kind::Show)
            return;
        if (node->go(node->pageIndex() + (event->button() == Qt::RightButton ? -1 : 1)))
            update();
    }

public:
    explicit Preview(const std::shared_ptr<Node> &node) : subject(node) {
        setAttribute(Qt::WA_DeleteOnClose);
        resize(900, 620);
    }
};

struct OfficeObject final : NativeObject {
    std::shared_ptr<Node> state;
    explicit OfficeObject(std::shared_ptr<Node> node) : state(std::move(node)) { state->receiver = this; }
    ~OfficeObject() override {
        if (state && state->receiver == this)
            state->receiver = nullptr;
    }
    OfficeObject *clone() const override { return new OfficeObject(*this); }
    QVariant property(const QString &key) const override { return state->get(key); }
    bool setProperty(const QString &key, const QVariant &value) override { return state->set(key, value); }
};
Object *makeObject(Kind kind) {
    if (int(kind) % 3 == 0)
        return new OfficeObject(std::make_shared<Node>(kind));
    if (int(kind) < 3)
        return new OfficeObject(excelNode(kind));
    if (int(kind) < 6)
        return new OfficeObject(wordNode(kind));
    return new OfficeObject(powerPointNode(kind));
}
i32 invoke(Object *self, int op, const QVariantList &args = {}) {
    auto object = dynamic_cast<OfficeObject *>(self);
    return object && object->state->invoke(op, args);
}
i32 attach(Object *self, Object *other, int op, bool add) {
    auto object = dynamic_cast<OfficeObject *>(self), source = dynamic_cast<OfficeObject *>(other);
    if (!object || !source)
        return false;
    if (op == 34 && object->state->kind == Kind::Show)
        return object->state->invoke(op, {});
    return object->state->bind(source->state, add);
}
Object *lastError(Object *self) {
    auto object = dynamic_cast<OfficeObject *>(self);
    return text(object ? object->state->errorMessage : QString("办公对象尚未创建"));
}
} // namespace

Node::Node(Kind id) : kind(id) {
    props = {{"宽", 900},
             {"高", 620},
             {"显示比例", 100},
             {"允许事件", true},
             {"默认字体名", "Calibri"},
             {"默认字体大小", 11},
             {"版本", "Open XML"}};
}
Node::~Node() {
    hide();
}
QVariant Node::get(const QString &name) const {
    if (name == "是否已创建")
        return created;
    return props.value(name);
}
bool Node::set(const QString &name, const QVariant &value) {
    props[name] = value;
    if (isApp() && created) {
        if (auto active = focused.lock()) {
            if (name == "显示") {
                if (value.toBool())
                    active->display(flag("全屏显示"));
                else
                    active->hide();
            } else if (active->preview)
                active->display(flag("全屏显示"));
        }
    }
    changed();
    return true;
}
void Node::fire(const QString &name) {
    auto parent = isApp() ? shared_from_this() : owner;
    if (parent && parent->receiver && parent->flag("允许事件"))
        parent->receiver->notify(name, {});
}
void Node::focus() {
    if (!owner || !isDocument())
        return;
    auto before = owner->focused.lock();
    if (before && before.get() != this)
        before->hide();
    owner->focused = shared_from_this();
    if (owner->flag("显示"))
        display(owner->flag("全屏显示"));
}
void Node::changed() {
    if (preview)
        preview->update();
}
bool Node::display(bool fullscreen) {
    if (!haveGui())
        return failed("需要窗口程序才能显示文档");
    if (!preview)
        preview = new Preview(shared_from_this());
    auto app = isDocument() ? owner : owner ? owner->owner : nullptr;
    if (app) {
        auto title = app->label(kind == Kind::Documents ? "窗口标题" : "标题");
        preview->setWindowTitle(title.isEmpty() ? "易语言文档预览" : title);
        preview->resize(qBound(120, app->integer("宽"), 8192), qBound(90, app->integer("高"), 8192));
        if (app->props.contains("左") || app->props.contains("顶"))
            preview->move(app->integer("左"), app->integer("顶"));
    }
    if (fullscreen)
        preview->showFullScreen();
    else
        preview->showNormal();
    preview->raise();
    preview->activateWindow();
    return true;
}
void Node::hide() {
    if (preview) {
        preview->close();
        preview = nullptr;
    }
}
bool Node::print(int start, int end, const QString &file, int copies, bool collate, bool showPreview) {
    if (!haveGui())
        return failed("打印或打印预览需要窗口程序");
    if (pageCount() < 1)
        return failed("没有可以打印的页面");
    int first = qBound(1, start, pageCount()) - 1,
        last = end <= 0 ? pageCount() - 1 : qMin(end, pageCount()) - 1;
    if (last < first)
        return failed("无效的打印页码");
    auto paint = [this, first, last](QPagedPaintDevice *device) {
        QPainter p(device);
        if (!p.isActive())
            return false;
        p.setRenderHint(QPainter::Antialiasing);
        for (int page = first; page <= last; ++page) {
            if (page > first && !device->newPage())
                return false;
            draw(p, QRectF(0, 0, device->width(), device->height()), page);
        }
        return p.end();
    };
    if (!file.isEmpty()) {
        if (!localDocumentPath(file) || extension(file) != "pdf")
            return failed("打印文件仅支持本地 PDF");
        QSaveFile output(file);
        if (!output.open(QIODevice::WriteOnly))
            return failed("无法创建打印文件");
        {
            QPdfWriter pdf(&output);
            if (!paint(&pdf))
                return failed("PDF 输出失败");
        }
        return output.commit() || failed("无法保存打印文件");
    }
    QPrinter printer(QPrinter::HighResolution);
    printer.setCopyCount(qBound(1, copies, 99));
    printer.setCollateCopies(collate);
    if (showPreview) {
        QPrintPreviewDialog dialog(&printer);
        QObject::connect(&dialog, &QPrintPreviewDialog::paintRequested, &dialog,
                         [&paint](QPrinter *p) { paint(p); });
        dialog.exec();
        return true;
    }
    QPrintDialog dialog(&printer);
    return dialog.exec() == QDialog::Accepted && paint(&printer);
}
bool Node::bind(std::shared_ptr<Node> source, bool add) {
    errorMessage.clear();
    if (isApp() || int(source->kind) + 1 != int(kind) || !source->ready())
        return failed("请先创建程序并关联文档");
    hide();
    clear();
    owner = source;
    if (!initialize(add)) {
        owner.reset();
        return false;
    }
    focus();
    return true;
}
bool Node::invoke(int op, const QVariantList &args) {
    errorMessage.clear();
    if (isApp()) {
        if (op == 0) {
            created = true;
            return true;
        }
        if (op == 1 || op == 3) {
            if (auto active = focused.lock())
                active->hide();
            focused.reset();
            created = false;
            return true;
        }
        if (op == 4) {
            if (auto active = focused.lock())
                return active->display(flag("全屏显示"));
            return failed("请先关联文档");
        }
        return false;
    }
    if ((kind == Kind::Workbook && op == 7) ||
        ((kind == Kind::Slides || kind == Kind::Documents) && op == 6) ||
        (kind == Kind::Chart && op == 32) || (kind == Kind::Shapes && op == 26) ||
        (kind == Kind::Show && op == 34)) {
        hide();
        clear();
        if (owner && owner->focused.lock().get() == this)
            owner->focused.reset();
        owner.reset();
        return true;
    }
    if (!ready())
        return failed("程序未创建或对象尚未关联");
    bool ok = execute(op, args);
    if (!ok && errorMessage.isEmpty())
        failed("参数无效或当前文档状态不允许此操作");
    if (ok)
        changed();
    return ok;
}
bool Node::execute(int, const QVariantList &) {
    return false;
}
} // namespace e::office

extern "C" {
using namespace e::office;
using namespace e::rt;
Object *e_os_office_excelApp_new() {
    return makeObject(Kind::ExcelApp);
}
i32 e_os_excel_0(Object *self) {
    return invoke(self, 0);
}
void e_os_excel_1(Object *self) {
    invoke(self, 1);
}
void e_os_excel_3(Object *self) {
    invoke(self, 3);
}
void e_os_excel_4(Object *self) {
    invoke(self, 4);
}
Object *e_os_excel_36(Object *self) {
    return lastError(self);
}
Object *e_os_office_workbook_new() {
    return makeObject(Kind::Workbook);
}
i32 e_os_excel_6(Object *self, Object *a0) {
    return attach(self, a0, 6, true);
}
void e_os_excel_7(Object *self) {
    invoke(self, 7);
}
i32 e_os_excel_14(Object *self, Object *a0) {
    return invoke(self, 14, {str(a0)});
}
void e_os_excel_15(Object *self) {
    invoke(self, 15);
}
void e_os_excel_16(Object *self, Object *a0) {
    invoke(self, 16, {str(a0)});
}
void e_os_excel_17(Object *self) {
    invoke(self, 17);
}
void e_os_excel_18(Object *self, i32 a0, i32 a1, i32 a2, i32 a3, Object *a4, i32 a5, i32 a6, Object *a7) {
    invoke(self, 18, {a0, a1, a2, bool(a3), str(a4), bool(a5), bool(a6), str(a7)});
}
void e_os_excel_19(Object *self) {
    invoke(self, 19);
}
void e_os_excel_20(Object *self) {
    invoke(self, 20);
}
void e_os_excel_21(Object *self) {
    invoke(self, 21);
}
void e_os_excel_22(Object *self) {
    invoke(self, 22);
}
void e_os_excel_23(Object *self, Object *a0) {
    invoke(self, 23, {str(a0)});
}
void e_os_excel_24(Object *self, Object *a0, i32 a1, i32 a2, float a3, float a4, float a5, float a6) {
    invoke(self, 24, {str(a0), bool(a1), bool(a2), a3, a4, a5, a6});
}
void e_os_excel_25(Object *self) {
    invoke(self, 25);
}
void e_os_excel_26(Object *self) {
    invoke(self, 26);
}
void e_os_excel_27(Object *self) {
    invoke(self, 27);
}
void e_os_excel_28(Object *self) {
    invoke(self, 28);
}
void e_os_excel_29(Object *self) {
    invoke(self, 29);
}
void e_os_excel_30(Object *self, i32 a0, i32 a1, i32 a2) {
    invoke(self, 30, {a0, a1, a2});
}
Object *e_os_excel_37(Object *self) {
    return lastError(self);
}
Object *e_os_office_chart_new() {
    return makeObject(Kind::Chart);
}
void e_os_excel_31(Object *self, Object *a0) {
    attach(self, a0, 31, true);
}
void e_os_excel_32(Object *self) {
    invoke(self, 32);
}
i32 e_os_excel_34(Object *self, i32 a0, Object *a1, i32 a2) {
    return invoke(self, 34, {a0, str(a1), a2});
}
i32 e_os_excel_35(Object *self) {
    return invoke(self, 35);
}
Object *e_os_excel_38(Object *self) {
    return lastError(self);
}
Object *e_os_office_wordApp_new() {
    return makeObject(Kind::WordApp);
}
i32 e_os_word_0(Object *self) {
    return invoke(self, 0);
}
void e_os_word_1(Object *self) {
    invoke(self, 1);
}
void e_os_word_3(Object *self) {
    invoke(self, 3);
}
void e_os_word_4(Object *self) {
    invoke(self, 4);
}
Object *e_os_word_33(Object *self) {
    return lastError(self);
}
Object *e_os_office_documents_new() {
    return makeObject(Kind::Documents);
}
i32 e_os_word_5(Object *self, Object *a0, i32 a1) {
    return attach(self, a0, 5, bool(a1));
}
void e_os_word_6(Object *self) {
    invoke(self, 6);
}
i32 e_os_word_11(Object *self) {
    return invoke(self, 11);
}
i32 e_os_word_12(Object *self, Object *a0) {
    return invoke(self, 12, {str(a0)});
}
i32 e_os_word_32(Object *self) {
    return invoke(self, 32);
}
void e_os_word_13(Object *self, Object *a0) {
    invoke(self, 13, {str(a0)});
}
void e_os_word_14(Object *self) {
    invoke(self, 14);
}
void e_os_word_15(Object *self) {
    invoke(self, 15);
}
void e_os_word_17(Object *self) {
    invoke(self, 17);
}
void e_os_word_18(Object *self, i32 a0, Object *a1) {
    invoke(self, 18, {a0, str(a1)});
}
void e_os_word_19(Object *self) {
    invoke(self, 19);
}
void e_os_word_20(Object *self, i32 a0, i32 a1, i32 a2, Object *a3) {
    invoke(self, 20, {a0, a1, a2, str(a3)});
}
void e_os_word_21(Object *self, i32 a0, i32 a1, i32 a2) {
    invoke(self, 21, {a0, a1, a2});
}
void e_os_word_22(Object *self, i32 a0, i32 a1, i32 a2) {
    invoke(self, 22, {a0, a1, a2});
}
void e_os_word_23(Object *self, i32 a0, i32 a1, i32 a2) {
    invoke(self, 23, {a0, a1, a2});
}
void e_os_word_24(Object *self, i32 a0, i32 a1, i32 a2) {
    invoke(self, 24, {a0, a1, a2});
}
Object *e_os_word_34(Object *self) {
    return lastError(self);
}
Object *e_os_office_shapes_new() {
    return makeObject(Kind::Shapes);
}
i32 e_os_word_25(Object *self, Object *a0) {
    return attach(self, a0, 25, true);
}
void e_os_word_26(Object *self) {
    invoke(self, 26);
}
i32 e_os_word_28(Object *self, Object *a0, i32 a1, i32 a2, float a3, float a4, float a5, float a6) {
    return invoke(self, 28, {str(a0), bool(a1), bool(a2), a3, a4, a5, a6});
}
i32 e_os_word_29(Object *self, i32 a0, float a1, float a2, float a3, float a4) {
    return invoke(self, 29, {a0, a1, a2, a3, a4});
}
i32 e_os_word_30(Object *self, Object *a0, i32 a1, float a2, float a3, float a4, float a5) {
    return invoke(self, 30, {str(a0), a1, a2, a3, a4, a5});
}
i32 e_os_word_31(Object *self, Object *a0, i32 a1, Object *a2, float a3, i32 a4, i32 a5, float a6,
                 float a7) {
    return invoke(self, 31, {str(a0), a1, str(a2), a3, bool(a4), bool(a5), a6, a7});
}
Object *e_os_word_35(Object *self) {
    return lastError(self);
}
Object *e_os_office_pptApp_new() {
    return makeObject(Kind::PptApp);
}
i32 e_os_ppt_0(Object *self) {
    return invoke(self, 0);
}
void e_os_ppt_1(Object *self) {
    invoke(self, 1);
}
void e_os_ppt_3(Object *self) {
    invoke(self, 3);
}
void e_os_ppt_4(Object *self) {
    invoke(self, 4);
}
Object *e_os_ppt_48(Object *self) {
    return lastError(self);
}
Object *e_os_office_slides_new() {
    return makeObject(Kind::Slides);
}
i32 e_os_ppt_5(Object *self, Object *a0, i32 a1) {
    return attach(self, a0, 5, bool(a1));
}
void e_os_ppt_6(Object *self) {
    invoke(self, 6);
}
i32 e_os_ppt_14(Object *self, Object *a0, i32 a1, i32 a2, i32 a3) {
    return invoke(self, 14, {str(a0), bool(a1), bool(a2), bool(a3)});
}
i32 e_os_ppt_15(Object *self, Object *a0, i32 a1, i32 a2) {
    return invoke(self, 15, {str(a0), a1, bool(a2)});
}
i32 e_os_ppt_16(Object *self) {
    return invoke(self, 16);
}
i32 e_os_ppt_17(Object *self, i32 a0, i32 a1, Object *a2, i32 a3, i32 a4) {
    return invoke(self, 17, {a0, a1, str(a2), a3, bool(a4)});
}
i32 e_os_ppt_19(Object *self, i32 a0, i32 a1) {
    return invoke(self, 19, {a0, a1});
}
i32 e_os_ppt_20(Object *self, i32 a0) {
    return invoke(self, 20, {a0});
}
i32 e_os_ppt_21(Object *self) {
    return invoke(self, 21);
}
i32 e_os_ppt_23(Object *self, Object *a0, i32 a1, i32 a2, i32 a3, i32 a4, i32 a5, i32 a6) {
    return invoke(self, 23, {str(a0), bool(a1), bool(a2), a3, a4, a5, a6});
}
i32 e_os_ppt_24(Object *self, i32 a0, i32 a1, i32 a2, i32 a3, i32 a4) {
    return invoke(self, 24, {a0, a1, a2, a3, a4});
}
i32 e_os_ppt_25(Object *self, i32 a0, Object *a1, Object *a2, i32 a3, i32 a4, i32 a5, i32 a6, i32 a7) {
    return invoke(self, 25, {a0, str(a1), str(a2), a3, bool(a4), bool(a5), a6, a7});
}
i32 e_os_ppt_26(Object *self, Object *a0, i32 a1, i32 a2, i32 a3, i32 a4, i32 a5, i32 a6, i32 a7, i32 a8,
                i32 a9, i32 a10, i32 a11, i32 a12, i32 a13) {
    return invoke(self, 26, {str(a0), a1, a2, a3, a4, a5, bool(a6), a7, a8, a9, a10, bool(a11), a12, a13});
}
i32 e_os_ppt_27(Object *self, i32 a0, i32 a1, i32 a2, float a3) {
    return invoke(self, 27, {a0, a1, a2, a3});
}
i32 e_os_ppt_28(Object *self, i32 a0, i32 a1, i32 a2, i32 a3) {
    return invoke(self, 28, {a0, a1, a2, a3});
}
i32 e_os_ppt_29(Object *self, i32 a0, i32 a1, i32 a2) {
    return invoke(self, 29, {a0, a1, a2});
}
i32 e_os_ppt_30(Object *self, i32 a0) {
    return invoke(self, 30, {a0});
}
i32 e_os_ppt_31(Object *self, i32 a0) {
    return invoke(self, 31, {a0});
}
i32 e_os_ppt_32(Object *self, Object *a0) {
    return invoke(self, 32, {str(a0)});
}
Object *e_os_ppt_49(Object *self) {
    return lastError(self);
}
Object *e_os_office_show_new() {
    return makeObject(Kind::Show);
}
i32 e_os_ppt_33(Object *self, Object *a0) {
    return attach(self, a0, 33, true);
}
void e_os_ppt_34(Object *self, Object *a0) {
    attach(self, a0, 34, true);
}
i32 e_os_ppt_38(Object *self) {
    return invoke(self, 38);
}
void e_os_ppt_39(Object *self) {
    invoke(self, 39);
}
i32 e_os_ppt_40(Object *self, i32 a0) {
    return invoke(self, 40, {a0});
}
i32 e_os_ppt_41(Object *self) {
    return invoke(self, 41);
}
i32 e_os_ppt_42(Object *self) {
    return invoke(self, 42);
}
i32 e_os_ppt_43(Object *self) {
    return invoke(self, 43);
}
i32 e_os_ppt_44(Object *self) {
    return invoke(self, 44);
}
i32 e_os_ppt_45(Object *self, i32 a0, i32 a1) {
    return invoke(self, 45, {a0, a1});
}
i32 e_os_ppt_46(Object *self) {
    return invoke(self, 46);
}
i32 e_os_ppt_47(Object *self, i32 a0, i32 a1, i32 a2, i32 a3, i32 a4) {
    return invoke(self, 47, {a0, a1, a2, a3, a4});
}
Object *e_os_ppt_50(Object *self) {
    return lastError(self);
}
} // extern "C"
