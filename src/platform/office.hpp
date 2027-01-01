#pragma once
#include "../libs/zip.hpp"
#include "../rt.hpp"
#include <QDomDocument>
#include <QtWidgets>
#include <memory>

namespace e::office {
using namespace e::rt;
using Attrs = QMap<QString, QString>;
using Element = QDomElement;
using Document = QDomDocument;
using Elements = QVector<QDomElement>;
constexpr int maxPages = 1024, maxShapes = 8192;

inline const QString relNs = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
inline const QString drawNs = "http://schemas.openxmlformats.org/drawingml/2006/main";
inline const QString sheetNs = "http://schemas.openxmlformats.org/spreadsheetml/2006/main";
inline const QString wordNs = "http://schemas.openxmlformats.org/wordprocessingml/2006/main";
inline const QString slideNs = "http://schemas.openxmlformats.org/presentationml/2006/main";
inline const QString officeMime = "application/vnd.openxmlformats-officedocument.";
inline QString number(double value) {
    return QString::number(value, 'g', 12);
}
inline QString emu(double points) {
    return QString::number(qRound64(qBound(-100000., points, 100000.) * 12700));
}
inline double points(const QString &emu) {
    return emu.toDouble() / 12700.;
}
inline QString localName(const Element &e) {
    return e.tagName().section(':', -1);
}
inline int arg(const QVariantList &a, int i) {
    return a.value(i).toInt();
}
inline QString string(const QVariantList &a, int i = 0) {
    return a.value(i).toString();
}
inline QString path(const QVariantList &a, int i = 0) {
    return string(a, i).replace('\\', '/');
}
QString colorName(int bgr);
int colorValue(QString rgb);
QString extension(const QString &file);
bool readLocal(const QString &file, QByteArray &data);
bool saveLocal(const QString &file, const QByteArray &data);
bool readText(const QString &file, QString &value);
QImage raster(const QByteArray &bytes);
QByteArray picture(const QString &file);
Document xml(const QString &name, const Attrs &attrs = {});
Element append(QDomNode parent, const QString &name, const Attrs &attrs = {});
Element ensure(Element parent, const QString &name);
Element child(QDomNode parent, const QString &name);
Elements children(QDomNode parent, const QString &name = {});
Elements descendants(QDomNode parent, const QString &name);
void removeChildren(Element parent, const QString &name = {});
void setText(Element entry, const QString &text);
QString joinedText(Element node, const QString &name = "t");
QRectF position(const QVariantList &args, int at);

// Relationships resolve against package member names only. No ZIP member
// or relationship creates a file, launches a handler or performs a request.
class Package {
    QMap<QString, Document> docs;
    PackageParts blobs;
    int mediaId = 0;

public:
    bool open(const QString &file, const QString &rootName);
    bool save(const QString &file) const;
    void init(const QString &rootName, Document doc, const QString &mime);
    void put(const QString &name, Document doc, const QString &mime = {});
    void remove(const QString &name);
    Document doc(const QString &name) const { return docs.value(name); }
    Element root(const QString &name) const { return doc(name).documentElement(); }
    bool contains(const QString &name) const { return docs.contains(name) || blobs.contains(name); }
    QString link(const QString &source, const QString &type, const QString &target);
    QString target(const QString &source, const QString &id) const;
    QString byType(const QString &source, const QString &type) const;
    void unlink(const QString &source, const QString &id);
    QString addPicture(const QString &source, const QString &file);
    QString embedPng(const QString &source, const QByteArray &bytes);
    QImage image(const QString &source, const QString &id) const;
    QString unused(const QString &pattern) const;
};

enum class Kind { ExcelApp, Workbook, Chart, WordApp, Documents, Shapes, PptApp, Slides, Show };
class Node : public std::enable_shared_from_this<Node> {
public:
    const Kind kind;
    QVariantMap props;
    QString errorMessage;
    std::shared_ptr<Node> owner;
    std::weak_ptr<Node> focused;
    QPointer<QWidget> preview;
    NativeObject *receiver = nullptr;
    bool created = false;

    explicit Node(Kind id);
    virtual ~Node();
    bool isApp() const { return int(kind) % 3 == 0; }
    bool isDocument() const { return int(kind) % 3 == 1; }
    bool ready() const { return isApp() ? created : owner && owner->ready(); }
    bool failed(const QString &text) {
        errorMessage = text;
        return false;
    }
    int integer(const QString &field) const { return props.value(field).toInt(); }
    double real(const QString &field) const { return props.value(field).toDouble(); }
    QString label(const QString &field) const { return props.value(field).toString(); }
    bool flag(const QString &field) const { return props.value(field).toBool(); }
    void fire(const QString &name);
    void focus();
    void changed();
    bool display(bool fullscreen = false);
    void hide();
    bool print(int first, int last, const QString &file, int copies, bool collate, bool preview);
    bool bind(std::shared_ptr<Node> source, bool add);
    bool invoke(int op, const QVariantList &args);
    virtual bool initialize(bool) { return true; }
    virtual void clear() {}
    virtual bool execute(int, const QVariantList &);
    virtual QVariant get(const QString &name) const;
    virtual bool set(const QString &name, const QVariant &value);
    virtual int pageCount() const { return 0; }
    virtual int pageIndex() const { return 0; }
    virtual bool go(int) { return false; }
    virtual void draw(QPainter &, const QRectF &, int) const {}
};
std::shared_ptr<Node> excelNode(Kind kind);
QSize worksheetExtent(const std::shared_ptr<Node> &workbook);
std::shared_ptr<Node> wordNode(Kind kind);
std::shared_ptr<Node> powerPointNode(Kind kind);
} // namespace e::office
