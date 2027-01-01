#include "htmlview.hpp"
#include "../rt.hpp"
#include "../platform/http.hpp"
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPageSetupDialog>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QtEndian>
#include <memory>

namespace e::rt {
namespace {
constexpr int maxBody = 8 * 1024 * 1024, maxHistory = 32 * 1024 * 1024;
constexpr qint64 maxPixels = 16000000;
const QStringList events{"即将跳转", "跳转完毕",       "载入开始",   "载入进度改变",   "载入完毕",
                         "已就绪",   "状态文本被改变", "标题被改变", "命令状态被改变", "即将打开新窗口"};

struct Page {
    QUrl url;
    QString address, title;
    QByteArray body, mime, charset;
    int scroll = 0;
    bool posted = false;
    int size() const { return body.size() + 2 * address.size(); }
};
bool remote(const QUrl &url) {
    return url.scheme() == "http" || url.scheme() == "https";
}
bool webAddress(const QUrl &url) {
    return remote(url) && url.isValid() && !url.host().isEmpty() && !url.authority().contains('@');
}
bool local(const QUrl &url) {
    if (!url.isLocalFile() || !url.host().isEmpty())
        return false;
    auto path = QDir::fromNativeSeparators(url.toLocalFile());
    return !path.isEmpty() && !path.contains(QChar::Null) && !path.startsWith("//") &&
           !path.startsWith("\\\\");
}
bool readFile(const QString &path, QByteArray &data) {
    QFileInfo info(path);
    if (!info.isFile() || info.size() > maxBody)
        return false;
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly))
        return false;
    data = input.read(maxBody + 1);
    return data.size() <= maxBody && input.error() == QFileDevice::NoError;
}
void mediaType(Page &page, const QByteArray &header) {
    auto fields = header.split(';');
    page.mime = fields.takeFirst().trimmed().toLower();
    for (auto field : fields) {
        field = field.trimmed();
        if (field.toLower().startsWith("charset="))
            page.charset = field.mid(8).trimmed().replace("\"", "");
    }
}
bool inlineData(Page &page) {
    auto encoded = page.url.toEncoded(QUrl::RemoveFragment);
    int comma = encoded.indexOf(',');
    if (comma < 5 || comma > 256 || encoded.size() > maxBody * 2)
        return false;
    auto header = encoded.mid(5, comma - 5);
    mediaType(page, header);
    if (page.mime.isEmpty())
        page.mime = "text/plain";
    auto data = QByteArray::fromPercentEncoding(encoded.mid(comma + 1));
    if (header.toLower().endsWith(";base64")) {
        auto decoded = QByteArray::fromBase64Encoding(data, QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded)
            return false;
        data = std::move(decoded.decoded);
    }
    if (data.size() > maxBody)
        return false;
    page.body = std::move(data);
    return true;
}
QByteArray imageFormat(const QByteArray &data) {
    if (data.startsWith("\x89PNG\r\n\x1a\n"))
        return "png";
    if (data.startsWith("\xff\xd8\xff"))
        return "jpeg";
    if (data.startsWith("GIF8"))
        return "gif";
    if (data.startsWith("BM"))
        return "bmp";
    if (data.startsWith("RIFF") && data.mid(8, 4) == "WEBP")
        return "webp";
    return {};
}
QImage raster(const QByteArray &data, qint64 &remaining) {
    auto format = imageFormat(data);
    if (format.isEmpty())
        return {};
    QBuffer input;
    input.setData(data);
    input.open(QIODevice::ReadOnly);
    QImageReader reader(&input, format);
    reader.setAutoDetectImageFormat(false);
    auto size = reader.size();
    qint64 pixels = qint64(size.width()) * size.height();
    if (size.isEmpty() || size.width() > 8192 || size.height() > 8192 || pixels > remaining)
        return {};
    remaining -= pixels;
    return reader.read();
}
QImage missingImage() {
    // A valid placeholder prevents the Qt image handler from retrying a
    // rejected URI as a local path.
    QImage image(1, 1, QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    return image;
}
class Document final : public QTextDocument {
    QString directory;
    qint64 remaining = maxPixels;
    int attempts = 0;
    QVariant loadResource(int type, const QUrl &url) override {
        // Never delegate a URI to the default browser, stylesheet or image
        // loaders. Remote documents have no local filesystem base at all.
        if (type != ImageResource)
            return QByteArray("");
        if (++attempts > 256 || remaining <= 0)
            return missingImage();
        Page image;
        image.url = url;
        if (url.scheme() == "data") {
            if (!inlineData(image) || !image.mime.startsWith("image/"))
                return missingImage();
        } else if (!directory.isEmpty() && local(url)) {
            auto path = QFileInfo(url.toLocalFile()).canonicalFilePath();
            auto member = QDir(directory).relativeFilePath(path);
            if (path.isEmpty() || member.startsWith("../") || member == ".." ||
                QDir::isAbsolutePath(member) || !readFile(path, image.body))
                return missingImage();
        } else
            return missingImage();
        auto picture = raster(image.body, remaining);
        return picture.isNull() ? missingImage() : picture;
    }

public:
    explicit Document(QObject *parent) : QTextDocument(parent) {}
    bool render(Page &page, const QFont &font) {
        setDefaultFont(font);
        if (local(page.url))
            directory = QFileInfo(page.url.toLocalFile()).canonicalPath();
        setBaseUrl(page.url);
        if (page.mime.startsWith("image/")) {
            auto picture = raster(page.body, remaining);
            if (picture.isNull())
                return false;
            addResource(ImageResource, QUrl("ecc-image:/document"), picture);
            QTextCursor(this).insertImage("ecc-image:/document");
        } else {
            bool html = page.mime == "text/html" || page.mime == "application/xhtml+xml";
            if (!html && page.mime != "text/plain" && page.mime != "text/xml" &&
                page.mime != "application/xml" && page.mime != "application/json")
                return false;
            auto fallback = QTextCodec::codecForName(
                QString::fromUtf8(page.body).toUtf8() == page.body ? "UTF-8" : "GB18030");
            auto codec = page.charset.isEmpty() ? nullptr : QTextCodec::codecForName(page.charset);
            if (!codec)
                codec = html ? QTextCodec::codecForHtml(page.body, fallback)
                             : QTextCodec::codecForUtfText(page.body, fallback);
            if (!codec)
                return false;
            auto text = codec->toUnicode(page.body);
            if (text.contains(QChar::Null))
                return false;
            if (html)
                setHtml(text);
            else
                setPlainText(text);
        }
        page.title = metaInformation(DocumentTitle).simplified().left(1024);
        if (page.title.isEmpty() && local(page.url))
            page.title = QFileInfo(page.url.toLocalFile()).fileName();
        if (page.title.isEmpty() && remote(page.url))
            page.title = page.url.host();
        return true;
    }
};

bool postHeaders(QNetworkRequest &request, QString headers) {
    if (headers.size() > 8192)
        return false;
    request.setRawHeader("Content-Type", "application/x-www-form-urlencoded");
    QSet<QByteArray> seen;
    for (auto line : headers.replace("\r\n", "\n").split('\n', Qt::SkipEmptyParts)) {
        int colon = line.indexOf(':');
        if (colon <= 0)
            return false;
        for (auto c : line)
            if (c.unicode() < 32 || c.unicode() > 126)
                return false;
        auto key = line.left(colon).trimmed().toLatin1().toLower();
        auto value = line.mid(colon + 1).trimmed().toLatin1();
        if ((key != "content-type" && key != "accept" && key != "accept-language") || value.isEmpty() ||
            seen.contains(key))
            return false;
        request.setRawHeader(key, value);
        seen.insert(key);
    }
    return true;
}

class HtmlView final : public QTextBrowser {
    QMap<QString, EventHandler> handlers;
    QMap<QString, QPointer<HtmlView>> targets;
    QVector<Page> history;
    QFont baseFont;
    int position = -1, fontSize = 2, progress = -1;
    bool offline = false, silent = false, preview = false, busy = false;
    quint64 revision = 0;
    QString address, status, caption, initial;
    std::unique_ptr<QPrinter> printer;
    QNetworkAccessManager *network = nullptr;
    QNetworkReply *reply = nullptr;
    Page receiving;
    QWidget *searchBar = nullptr;
    QLineEdit *query = nullptr;

    QVariant loadResource(int type, const QUrl &) override {
        if (type == QTextDocument::ImageResource)
            return missingImage();
        return QByteArray("");
    }
    bool fire(int event, QVariantList args = {}, bool cancelable = false) {
        auto callback = handlers.value(events.at(event));
        if (!callback)
            return true;
        QPointer<HtmlView> alive = this;
        auto token = revision;
        int result = callback(&args);
        return alive && revision == token && !(cancelable && result > 0);
    }
    bool setStatus(const QString &value) {
        if (status == value)
            return true;
        status = value;
        return fire(6);
    }
    bool setProgress(int value) {
        if (value == progress)
            return true;
        progress = value;
        return fire(3, {value});
    }
    void abortTransfer() {
        if (!reply)
            return;
        auto old = reply;
        reply = nullptr;
        disconnect(old, nullptr, this, nullptr);
        old->abort();
        old->deleteLater();
        receiving = Page{};
    }
    bool failed(const QString &reason) {
        bool started = busy;
        busy = false;
        abortTransfer();
        address = position < 0 ? initial : history.at(position).address;
        setToolTip(silent ? QString{} : reason);
        if (setStatus(reason) && started && fire(4))
            fire(5);
        return false;
    }
    QFont contentFont() const {
        QFont result = baseFont;
        if (result.pointSizeF() > 0)
            result.setPointSizeF(qMax(6.0, result.pointSizeF() + 2 * (fontSize - 2)));
        else
            result.setPixelSize(qMax(8, result.pixelSize() + 3 * (fontSize - 2)));
        return result;
    }
    bool display(Page page, int target) {
        auto content = std::make_unique<Document>(this);
        if (!content->render(page, contentFont()))
            return failed("无法显示此文档类型或文档数据无效");
        auto back = position > 0, forward = position + 1 < history.size();
        if (position >= 0)
            history[position].scroll = verticalScrollBar()->value();
        if (target < 0) {
            history.resize(position + 1);
            history << page;
            int bytes = 0;
            for (auto &entry : history)
                bytes += entry.size();
            while (history.size() > 1 && (bytes > maxHistory || history.size() > 64)) {
                bytes -= history.first().size();
                history.removeFirst();
            }
            position = history.size() - 1;
        } else {
            position = target;
            history[position] = page;
        }
        setDocument(content.release());
        if (page.url.hasFragment())
            scrollToAnchor(page.url.fragment());
        else
            verticalScrollBar()->setValue(page.scroll);
        bool changed = caption != page.title;
        caption = page.title;
        setToolTip({});
        if ((changed && !fire(7)) || !fire(1) || !setProgress(100))
            return false;
        busy = false;
        if ((back != (position > 0) && !fire(8, {1, position > 0})) ||
            (forward != (position + 1 < history.size()) && !fire(8, {0, position + 1 < history.size()})))
            return false;
        return setStatus("就绪") && fire(4) && fire(5);
    }
    bool navigate(Page page, int target = -1, bool stored = false, const QByteArray *post = nullptr,
                  const QString &headers = {});
    void fetch(Page page, int target, QNetworkRequest request, const QByteArray *post);
    void stop() {
        if (!busy)
            return;
        ++revision;
        failed("已停止");
    }
    void jump(const QString &address, const QString &chm = {}, const QString &target = {});
    void search();
    void printCommand(int command);
    void saveDocument();
    void execute(int command);
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

public:
    HtmlView(const QJsonObject &settings, QWidget *parent);
    ~HtmlView() override { abortTransfer(); }
    bool bind(const QString &event, EventHandler h) {
        if (!events.contains(event))
            return false;
        handlers[event] = std::move(h);
        return true;
    }
    std::optional<QString> read(const QString &key) const;
    bool write(const QString &key, const QString &value);
    std::optional<QVariant> command(int op, const QVariantList &args);
    void setSource(const QUrl &url) override;
    void backward() override {
        if (position > 0)
            navigate(history.at(position - 1), position - 1, true);
    }
    void forward() override {
        if (position + 1 < history.size())
            navigate(history.at(position + 1), position + 1, true);
    }
    void home() override {
        if (history.isEmpty())
            jump(initial);
        else
            navigate(history.first(), 0, true);
    }
    void reload() override {
        if (position < 0) {
            jump(initial);
            return;
        }
        auto page = history.at(position);
        navigate(page, position, page.posted);
    }
};

HtmlView::HtmlView(const QJsonObject &settings, QWidget *parent) : QTextBrowser(parent), baseFont(font()) {
    auto raw = QByteArray::fromBase64(settings["原属性"].toString().toLatin1());
    auto value = [&](int i) {
        return qFromLittleEndian<qint32>(raw.constData() + i * 4);
    };
    if (raw.size() >= 20 && value(0) == 1) {
        fontSize = value(1);
        offline = value(2) != 0;
        silent = value(3) != 0;
        int length = value(4);
        if (length > 0 && length <= raw.size() - 20)
            initial = decode(raw.mid(20, length)).section(QChar::Null, 0, 0);
    }
    fontSize = qBound(0, settings["字体大小"].toInt(fontSize), 4);
    offline = settings["离线浏览"].toBool(offline);
    silent = settings["静默"].toBool(silent);
    preview = settings["允许设计时预览"].toBool();
    // Opening an imported form must never start a download. Keep the design
    // address visible, and fetch only on an explicit navigation request.
    initial = address = settings["地址"].toString(initial);
    setOpenLinks(false);
    setOpenExternalLinks(false);
    setAcceptDrops(false);
    viewport()->setAcceptDrops(false);
    setDocument(new Document(this));
    connect(this, &QTextBrowser::anchorClicked, this, &HtmlView::setSource);
    connect(this, qOverload<const QUrl &>(&QTextBrowser::highlighted), this, [this](const QUrl &link) {
        if (!busy && position >= 0)
            setStatus(link.isEmpty() ? "就绪" : link.toDisplayString(QUrl::RemoveUserInfo));
    });
}
void HtmlView::fetch(Page page, int target, QNetworkRequest request, const QByteArray *post) {
    if (!network) {
        network = new QNetworkAccessManager(this);
        network->setProxy(QNetworkProxy::NoProxy);
    }
    http::prepare(request);
    page.body.clear();
    page.charset.clear();
    receiving = std::move(page);
    reply = post ? network->post(request, *post) : network->get(request);
    reply->setReadBufferSize(65536);
    connect(reply, &QNetworkReply::readyRead, this, [this] {
        if (reply->bytesAvailable() > maxBody - receiving.body.size()) {
            failed("网页内容过大");
            return;
        }
        receiving.body += reply->readAll();
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 read, qint64 total) {
        if (total > maxBody || read > maxBody) {
            failed("网页内容过大");
            return;
        }
        if (total > 0 && read > 0)
            setProgress(qBound(1, int(100 * read / total), 99));
    });
    connect(reply, &QNetworkReply::finished, this, [this, target] {
        auto response = reply;
        reply = nullptr;
        response->deleteLater();
        Page page = std::move(receiving);
        receiving = Page{};
        auto code = response->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code >= 300 && code < 400) {
            failed("网页要求重定向，请明确指定目标地址");
            return;
        }
        if (response->error() != QNetworkReply::NoError || code < 200 || code >= 300) {
            failed("文档下载失败    " + response->errorString());
            return;
        }
        if (response->bytesAvailable() > maxBody - page.body.size()) {
            failed("网页内容过大");
            return;
        }
        page.body += response->readAll();
        mediaType(page, response->rawHeader("Content-Type"));
        if (page.mime.isEmpty())
            page.mime = "text/plain";
        display(std::move(page), target);
    });
}
bool HtmlView::navigate(Page page, int target, bool stored, const QByteArray *post,
                        const QString &headers) {
    auto &url = page.url;
    if (!url.isValid() || page.address.size() > maxBody * 2 ||
        (post && (post->size() > maxBody || !webAddress(url))))
        return false;
    if (!webAddress(url) && !local(url) && url.scheme() != "data" && url.scheme() != "about")
        return false;
    QNetworkRequest request(url);
    if (post && !postHeaders(request, headers))
        return false;
    auto prior = address;
    address = page.address;
    auto token = revision;
    QPointer<HtmlView> alive = this;
    if (!fire(0, {}, true)) {
        if (alive && revision == token)
            address = prior;
        return false;
    }
    ++revision;
    abortTransfer();
    busy = true;
    progress = -1;
    if (!fire(2) || !setStatus("正在载入") || !setProgress(0))
        return false;
    if (stored)
        return display(std::move(page), target);
    if (remote(url)) {
        if (offline)
            return failed("离线浏览已启用");
        page.posted = post != nullptr;
        fetch(std::move(page), target, request, post);
        return true;
    }
    if (local(url)) {
        auto file = url.toLocalFile();
        if (!readFile(file, page.body))
            return failed("无法读取本地文档或文档过大");
        auto suffix = QFileInfo(file).suffix().toLower();
        auto image = imageFormat(page.body);
        if (!image.isEmpty())
            page.mime = "image/" + image;
        else if (suffix == "html" || suffix == "htm" || suffix == "xhtml")
            page.mime = "text/html";
        else
            page.mime = "text/plain";
    } else if (url.scheme() == "data") {
        if (!inlineData(page))
            return failed("无效的内嵌文档");
    } else if (url.path() == "blank" || url.path() == "search") {
        page.mime = "text/html";
        page.body.clear();
        if (url.path() == "search") {
            QString html = "<title>搜索浏览记录</title><h3>搜索浏览记录</h3><ul>";
            for (int i = position; i >= 0; --i) {
                const auto &entry = history.at(i);
                if (entry.url.scheme() == "about")
                    continue;
                auto label = entry.title.isEmpty() ? entry.address.left(120) : entry.title;
                html += "<li><a href=\"history:" + QString::number(i) + "\">" + label.toHtmlEscaped() +
                        "</a></li>";
            }
            page.body = (html + "</ul>").toUtf8();
        }
    } else
        return failed("不支持的文档地址");
    return display(std::move(page), target);
}
void HtmlView::setSource(const QUrl &link) {
    if (position < 0 || !link.isValid())
        return;
    auto origin = history.at(position).url;
    if (origin == QUrl("about:search") && link.scheme() == "history") {
        bool ok = false;
        auto index = link.path().toInt(&ok);
        if (ok && index >= 0 && index < history.size())
            navigate(history.at(index), index, true);
        return;
    }
    auto target = origin.resolved(link);
    // Only an explicit application call may cross from a remote or inline
    // document to a local file. Never use a page-supplied <base> for trust.
    if (!webAddress(target) && !(local(origin) && local(target))) {
        setStatus("已阻止此文档打开本地文件或外部程序");
        return;
    }
    if (target.hasFragment() &&
        target.adjusted(QUrl::RemoveFragment) == origin.adjusted(QUrl::RemoveFragment)) {
        auto page = history.at(position);
        page.url = target;
        page.address = target.toDisplayString();
        navigate(std::move(page), -1, true);
        return;
    }
    jump(target.toString(QUrl::FullyEncoded));
}
void HtmlView::jump(const QString &input, const QString &chm, const QString &target) {
    if (!chm.isEmpty()) {
        setStatus("不支持 CHM 内嵌文档");
        return;
    }
    if (input.size() > maxBody * 2 || input.contains(QChar::Null)) {
        setStatus("无效的文档地址");
        return;
    }
    Page page;
    page.address = input.trimmed();
    if (page.address.startsWith("//") || page.address.startsWith("\\\\")) {
        setStatus("请指定本地文件或完整的 HTTP(S) 地址");
        return;
    }
    if (page.address.isEmpty())
        page.address = "about:blank";
    page.url = QUrl(page.address);
    if (page.url.isRelative() || QDir::isAbsolutePath(page.address))
        page.url = QUrl::fromLocalFile(QDir::current().absoluteFilePath(page.address));
    if (!webAddress(page.url) && !local(page.url) && page.url.scheme() != "data" &&
        page.url.scheme() != "about") {
        setStatus("不支持的文档地址");
        return;
    }
    if (target.isEmpty() || target == "_self" || target == "_top" || target == "_parent") {
        navigate(std::move(page));
        return;
    }
    auto view = targets.value(target);
    if (!view) {
        if (!fire(9, {}, true))
            return;
        auto dialog = new QDialog(this, Qt::Window);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->resize(800, 580);
        auto layout = new QVBoxLayout(dialog);
        layout->setContentsMargins(0, 0, 0, 0);
        view = new HtmlView({}, dialog);
        layout->addWidget(view);
        if (target != "_blank")
            targets.insert(target, view);
    }
    view->offline = offline;
    view->silent = silent;
    view->fontSize = fontSize;
    view->navigate(std::move(page));
    if (view) {
        view->window()->setWindowTitle(view->caption.isEmpty() ? view->address : view->caption);
        view->window()->show();
        view->window()->raise();
    }
}
void HtmlView::search() {
    if (!searchBar) {
        searchBar = new QWidget(this);
        auto layout = new QHBoxLayout(searchBar);
        layout->setContentsMargins(3, 2, 3, 2);
        query = new QLineEdit(searchBar);
        query->setPlaceholderText("查找文本");
        layout->addWidget(query);
        auto next = new QPushButton("下一个", searchBar);
        auto close = new QPushButton("关闭", searchBar);
        layout->addWidget(next);
        layout->addWidget(close);
        auto findNext = [this] {
            auto text = query->text();
            if (text.isEmpty())
                return;
            if (find(text))
                return;
            auto saved = textCursor();
            moveCursor(QTextCursor::Start);
            if (!find(text))
                setTextCursor(saved);
        };
        connect(next, &QPushButton::clicked, this, findNext);
        connect(query, &QLineEdit::returnPressed, this, findNext);
        connect(close, &QPushButton::clicked, this, [this] {
            searchBar->hide();
            setViewportMargins(0, 0, 0, 0);
            setFocus();
        });
        auto escape = new QShortcut(QKeySequence(Qt::Key_Escape), searchBar);
        escape->setContext(Qt::WidgetWithChildrenShortcut);
        connect(escape, &QShortcut::activated, close, &QPushButton::click);
    }
    int height = searchBar->sizeHint().height();
    setViewportMargins(0, height, 0, 0);
    searchBar->setGeometry(frameWidth(), frameWidth(), width() - 2 * frameWidth(), height);
    searchBar->show();
    query->setFocus();
    query->selectAll();
}
void HtmlView::saveDocument() {
    if (position < 0)
        return;
    QPointer<HtmlView> alive = this;
    auto file =
        QFileDialog::getSaveFileName(this, "另存为", "文档.html", "网页 (*.html *.htm);;纯文本 (*.txt)");
    if (!alive || file.isEmpty())
        return;
    // Export the rendered document, never the active markup of a downloaded page.
    auto data =
        (file.endsWith(".txt", Qt::CaseInsensitive) ? toPlainText() : document()->toHtml("UTF-8")).toUtf8();
    QSaveFile output(file);
    if (!output.open(QIODevice::WriteOnly) || output.write(data) != data.size() || !output.commit())
        setStatus("保存失败    " + output.errorString());
    else
        setStatus("已保存    " + file);
}
void HtmlView::printCommand(int command) {
    if (!printer)
        printer = std::make_unique<QPrinter>(QPrinter::HighResolution);
    printer->setDocName(caption);
    if (command == 7) {
        QPrintDialog dialog(printer.get(), this);
        if (dialog.exec() == QDialog::Accepted)
            print(printer.get());
    } else if (command == 8) {
        QPrintPreviewDialog dialog(printer.get(), this);
        connect(&dialog, &QPrintPreviewDialog::paintRequested, this,
                [this](QPrinter *output) { print(output); });
        dialog.exec();
    } else {
        QPageSetupDialog dialog(printer.get(), this);
        dialog.exec();
    }
}
void HtmlView::execute(int command) {
    switch (command) {
        case 0:
            forward();
            break;
        case 1:
            backward();
            break;
        case 2:
            home();
            break;
        case 3: {
            QPointer<HtmlView> alive = this;
            jump("about:search");
            if (alive && position >= 0 && history.at(position).url == QUrl("about:search"))
                search();
            break;
        }
        case 4:
            reload();
            break;
        case 5:
            stop();
            break;
        case 6:
            saveDocument();
            break;
        case 7:
        case 8:
        case 9:
            printCommand(command);
            break;
    }
}
void HtmlView::keyPressEvent(QKeyEvent *event) {
    if (event->matches(QKeySequence::Find))
        search();
    else if (event->matches(QKeySequence::Refresh) || event->key() == Qt::Key_F5)
        reload();
    else if (event->matches(QKeySequence::Back))
        backward();
    else if (event->matches(QKeySequence::Forward))
        forward();
    else if (event->matches(QKeySequence::Save))
        saveDocument();
    else if (event->matches(QKeySequence::Print))
        printCommand(7);
    else if (event->key() == Qt::Key_Escape && busy)
        stop();
    else {
        QTextBrowser::keyPressEvent(event);
        return;
    }
    event->accept();
}
void HtmlView::resizeEvent(QResizeEvent *event) {
    QTextBrowser::resizeEvent(event);
    if (searchBar)
        searchBar->resize(width() - 2 * frameWidth(), searchBar->sizeHint().height());
}
void HtmlView::contextMenuEvent(QContextMenuEvent *event) {
    QMenu menu;
    auto add = [&](const QString &name, auto command, bool enabled = true) {
        menu.addAction(name, this, command)->setEnabled(enabled);
    };
    add("后退", &HtmlView::backward, position > 0);
    add("前进", &HtmlView::forward, position + 1 < history.size());
    add("刷新", &HtmlView::reload);
    add("停止", &HtmlView::stop, busy);
    menu.addSeparator();
    add("查找…", &HtmlView::search);
    add("复制", &HtmlView::copy, textCursor().hasSelection());
    add("全选", &HtmlView::selectAll);
    menu.addSeparator();
    add("另存为…", &HtmlView::saveDocument, position >= 0);
    add("打印…", [this] { printCommand(7); });
    menu.exec(event->globalPos());
}
std::optional<QString> HtmlView::read(const QString &key) const {
    if (key == "字体大小")
        return QString::number(fontSize);
    if (key == "离线浏览")
        return offline ? "真" : "假";
    if (key == "静默")
        return silent ? "真" : "假";
    if (key == "地址")
        return address;
    if (key == "状态条文本")
        return status;
    if (key == "标题")
        return caption;
    if (key == "允许设计时预览")
        return preview ? "真" : "假";
    return std::nullopt;
}
bool HtmlView::write(const QString &key, const QString &value) {
    bool on = value == "真" || value.toInt() != 0;
    if (key == "字体大小") {
        fontSize = qBound(0, value.toInt(), 4);
        document()->setDefaultFont(contentFont());
    } else if (key == "离线浏览") {
        offline = on;
        if (offline && reply)
            stop();
    } else if (key == "静默")
        silent = on;
    else if (key == "地址")
        jump(value);
    else if (key == "允许设计时预览")
        preview = on;
    else
        return false;
    return true;
}
std::optional<QVariant> HtmlView::command(int op, const QVariantList &args) {
    switch (op) {
        case 0:
            execute(args.value(0).toInt());
            break;
        case 1:
            jump(args.value(0).toString(), args.value(1).toString(), args.value(2).toString());
            break;
        case 2:
            return QVariant(position < 0 ? QString{} : QString::fromLatin1(history.at(position).mime));
        case 3:
            return QVariant(busy);
        case 4:
            return QVariant(!busy);
        case 8: {
            Page page;
            page.address = args.value(0).toString();
            page.url = QUrl(page.address, QUrl::StrictMode);
            auto body = args.value(1).toByteArray();
            return QVariant(navigate(std::move(page), -1, false, &body, args.value(2).toString()));
        }
        default:
            return std::nullopt;
    }
    return QVariant{};
}
} // namespace

QWidget *makeHtmlView(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "超文本浏览框" ? new HtmlView(settings, parent) : nullptr;
}
bool bindHtmlView(QObject *object, const QString &event, EventHandler handler) {
    auto view = dynamic_cast<HtmlView *>(object);
    return view && view->bind(event, std::move(handler));
}
std::optional<QString> readHtmlView(QObject *object, const QString &key) {
    if (auto view = dynamic_cast<HtmlView *>(object))
        return view->read(key);
    return std::nullopt;
}
bool writeHtmlView(QObject *object, const QString &key, const QString &value) {
    auto view = dynamic_cast<HtmlView *>(object);
    return view && view->write(key, value);
}
std::optional<QVariant> htmlviewCommand(QObject *object, int op, const QVariantList &args) {
    if (auto view = dynamic_cast<HtmlView *>(object))
        return view->command(op, args);
    return std::nullopt;
}
} // namespace e::rt
