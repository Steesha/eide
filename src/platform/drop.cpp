#include "../libs/extensions.hpp"
#include "../rt.hpp"
#include <algorithm>
#include <QAbstractScrollArea>
#include <QApplication>
#include <QDropEvent>
#include <QMimeData>

using namespace e::rt;
namespace {
constexpr auto registration = "_ecc_drop_receiver";
struct Registration {
    int id;
    QPointer<QWidget> widget;
    bool original;
};

struct Drop final : NativeObject, QObject {
    QVariantMap options{
        {"左边", 0},         {"顶边", 0},           {"宽度", 26},       {"高度", 26},
        {"标记", QString()}, {"可视", false},       {"禁止", false},    {"鼠标指针", QByteArray()},
        {"接收文本", false}, {"接收超文本", false}, {"接收URL", false}, {"接收文件", false}};
    QVector<Registration> active;
    ~Drop() override { remove(0); }
    NativeObject *clone() const override {
        // The form owns event bindings and registrations. A variable copy
        // gets the same options and starts with its own empty binding list.
        auto copy = new Drop;
        copy->options = options;
        return copy;
    }
    QVariant property(const QString &name) const override { return options.value(name); }
    bool setProperty(const QString &name, const QVariant &value) override {
        if (!options.contains(name))
            return false;
        options[name] = value;
        return true;
    }
    bool accepts(const QString &name) const { return options.value(name).toBool(); }
    bool remove(int id) {
        bool found = false;
        for (int n = active.size() - 1; n >= 0; --n) {
            if (id && active[n].id != id && active[n].widget)
                continue;
            auto entry = active.takeAt(n);
            auto target = entry.widget;
            if (!target)
                continue;
            found = true;
            target->removeEventFilter(this);
            target->setProperty(registration, QVariant());
            target->setAcceptDrops(entry.original);
        }
        return found;
    }
    bool install(int id) {
        auto target = qobject_cast<QWidget *>(controlFromHandle(id));
        if (!target)
            return false;
        QVector<QWidget *> recipients{target};
        if (auto area = qobject_cast<QAbstractScrollArea *>(target))
            recipients.append(area->viewport());
        for (auto item : recipients)
            if (!item || item->property(registration).isValid())
                return false;
        // Snapshot all original values before setAcceptDrops can propagate
        // from a scroll area to its viewport.
        active.erase(
            std::remove_if(active.begin(), active.end(), [](const Registration &r) { return !r.widget; }),
            active.end());
        for (auto item : recipients)
            active.append({id, item, item->acceptDrops()});
        for (auto item : recipients) {
            item->setProperty(registration, true);
            item->setAcceptDrops(true);
            item->installEventFilter(this);
        }
        return true;
    }
    QPair<QString, QString> payload(const QMimeData &data) const {
        if (data.hasUrls()) {
            QStringList paths, links;
            for (const auto &url : data.urls()) {
                if (!url.isValid() || url.isEmpty())
                    continue;
                if (url.isLocalFile())
                    paths << QDir::toNativeSeparators(url.toLocalFile());
                else
                    links << url.toString();
            }
            if (accepts("接收文件") && !paths.isEmpty())
                return {"得到文件", paths.join("\r\n")};
            if (accepts("接收URL") && !links.isEmpty())
                return {"得到URL", links.join("\r\n")};
        }
        if (accepts("接收超文本") && data.hasHtml())
            return {"得到超文本", data.html()};
        if (accepts("接收文本") && data.hasText())
            return {"得到文本", data.text()};
        return {};
    }
    bool eventFilter(QObject *, QEvent *event) override {
        if (accepts("禁止") || (event->type() != QEvent::DragEnter && event->type() != QEvent::DragMove &&
                                event->type() != QEvent::Drop))
            return false;
        auto drop = static_cast<QDropEvent *>(event);
        if (!(drop->possibleActions() & Qt::CopyAction) || !drop->mimeData())
            return false;
        const auto message = payload(*drop->mimeData());
        if (message.first.isEmpty())
            return false;
        drop->setDropAction(Qt::CopyAction);
        drop->accept();
        if (event->type() == QEvent::Drop) {
            // The user's handler may unbind this receiver or close the window.
            retain(this);
            notify(message.first, {message.second});
            release(this);
        }
        return true;
    }
};
} // namespace

extern "C" {
NativeObject *e_os_drop_new() {
    return new Drop;
}
i32 e_os_drop_register(NativeObject *receiver, i32 id, i32 enable) {
    if (!qApp || QThread::currentThread() != qApp->thread() || id <= 0)
        return 0;
    auto drop = dynamic_cast<Drop *>(receiver);
    return drop && (enable ? drop->install(id) : drop->remove(id));
}
}
