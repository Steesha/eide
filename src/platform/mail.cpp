#include "mail_mime.hpp"
#include "playback.hpp"
#include "../rt_array.hpp"

namespace e::rt::mail {
namespace {
struct Document final : NativeObject {
    Mail data;
    explicit Document(Mail value = std::make_shared<Message>()) : data(std::move(value)) {}
    Document *clone() const override { return new Document(data); }
};
struct Part final : NativeObject {
    Attachment data;
    explicit Part(Attachment value = {}) : data(std::move(value)) {}
    Part *clone() const override { return new Part(data); }
};

// No account, connection, or directory is associated with this collection.
// A failed replacement leaves the previous set and any snapshots intact.
struct Collection {
    QVector<Mail> items;
    int total = 0;
    QString error;
    int count() const {
        if (items.isEmpty())
            fail("未载入本地邮件，请先打开本地邮件或解析邮件字节集");
        return items.size();
    }
    int check(int index) const {
        int n = count();
        if (index < 1 || index > n)
            fail("邮件编号超出范围");
        return index - 1;
    }
    Mail add(const QByteArray &raw, bool append) {
        if (append && (items.size() >= 256 || raw.size() > 2 * maxBytes - total))
            fail("内存信箱超过 256 封或 32 MiB");
        auto item = Reader(raw).parse();
        if (!append) {
            items.clear();
            total = 0;
        }
        items.append(item);
        total += raw.size();
        return item;
    }
};
thread_local Collection box;

QByteArray readFile(const QString &path) {
    auto fileName = playback::localPath(QString(path).replace('\\', '/'));
    if (fileName.isEmpty() || !fileName.endsWith(".eml", Qt::CaseInsensitive))
        fail("请指定本地 .eml 邮件文件");
    QFileInfo info(fileName);
    if (!info.isFile() || info.size() > maxBytes || info.size() <= 0)
        fail("邮件文件不存在、为空或超过 16 MiB");
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly))
        fail("无法打开邮件文件");
    auto raw = file.read(maxBytes + 1);
    if (file.error() != QFile::NoError || raw.size() > maxBytes)
        fail("读取邮件文件失败或超出限制");
    return raw;
}
template <typename F> i32 operation(F task) {
    box.error.clear();
    try {
        task();
        return 1;
    } catch (const Failure &failure) {
        box.error = failure.message;
        return 0;
    }
}
template <typename F> Document *document(F load) {
    Mail value;
    if (operation([&] { value = load(); }))
        return new Document(std::move(value));
    return new Document;
}
void output(Array *out, bool strings, int n, bool all) {
    if (!out || out->managed != strings || out->make || out->dims.size() > 1)
        fail("邮件输出需要一维数组或单个变量");
    if (all || out->data.empty())
        out->resize(false, 1, &n);
}
} // namespace

extern "C" {
Document *e_mail_new() {
    return new Document;
}
Part *e_mail_part_new() {
    return new Part;
}
Document *e_mail_load(Object *path, Object *data, i32 file, i32 append) {
    return document([&] { return box.add(file ? readFile(str(path)) : bytes(data), append != 0); });
}
void e_mail_clear() {
    box = {};
}
i32 e_mail_info(i32 *count, i32 *size) {
    return operation([&] {
        int n = box.count();
        if (count)
            *count = n;
        if (size)
            *size = box.total;
    });
}
Document *e_mail_get(i32 index, i32 lines) {
    return document([&] { return preview(box.items.at(box.check(index)), lines); });
}
i32 e_mail_sizes(i32 index, i32 total, Array *out) {
    return operation([&] {
        int first = index == -1 ? 0 : box.check(index);
        int n = index == -1 ? box.count() : 1;
        if (index == -1 && total != -1 && total != n)
            fail("提供的邮件总数与本地邮件数量不一致");
        output(out, false, n, index == -1);
        for (int i = 0; i < n; ++i)
            out->data[size_t(i)].value = box.items.at(first + i)->raw.size();
    });
}
i32 e_mail_ids(i32 index, Array *out) {
    return operation([&] {
        int first = index == -1 ? 0 : box.check(index);
        int n = index == -1 ? box.count() : 1;
        for (int i = 0; i < n; ++i)
            if (box.items.at(first + i)->uid.isEmpty())
                fail("邮件头缺少 X-UIDL 和 Message-ID，无法确定本地序号");
        output(out, true, n, index == -1);
        for (int i = 0; i < n; ++i)
            replace(&out->data[size_t(i)].object, box.items.at(first + i)->uid);
    });
}
Object *e_mail_error() {
    return text(box.error);
}
Object *e_mail_field(Document *o, i32 field) {
    auto &m = *o->data;
    switch (field) {
        case 0:
            return text(m.address);
        case 1:
            return text(m.subject);
        case 2:
            return text(m.plain);
        case 3:
            return text(m.sender);
        case 4:
            return text(m.reply);
        case 5:
            return new Text(decoded(m.raw).toUtf8(), m.raw);
        case 6:
            return text(m.html);
        default:
            return text("");
    }
}
double e_mail_date(Document *o) {
    return o->data->date;
}
i32 e_mail_number(Document *o, i32 field) {
    return field == 0 ? o->data->raw.size() : o->data->parts.size();
}
Array *e_mail_parts(Document *o) {
    auto &parts = o->data->parts;
    auto out = new Array(true);
    out->make = []() -> Object * {
        return new Part;
    };
    i32 n = parts.size();
    out->resize(false, 1, &n);
    for (int i = 0; i < n; ++i)
        static_cast<Part *>(out->data[size_t(i)].object)->data = parts.at(i);
    return out;
}
Object *e_mail_part_field(Part *p, i32 field) {
    auto &a = p->data;
    switch (field) {
        case 0:
            return text(a.type);
        case 1:
            return text(a.filename);
        case 2:
            return text(a.encoding);
        case 3:
            return text(a.name);
        default:
            return text("");
    }
}
Object *e_mail_part_data(Part *p) {
    return new Text(p->data.data);
}
i32 e_mail_part_size(Part *p) {
    return p->data.data.size();
}
i32 e_mail_part_inline(Part *p) {
    return p->data.embedded;
}
}
} // namespace e::rt::mail
