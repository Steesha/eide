#include "../rt_array.hpp"
#include <cstring>

namespace e::rt::webform {
namespace {
constexpr int maxBody = 16 * 1024 * 1024, maxField = 1024 * 1024, maxHeader = 64 * 1024;
// Explicit lengths preserve embedded nulls for the single-line checks.
QString formText(const Object *value) {
    auto data = bytes(value);
    return QString::fromUtf8(data.constData(), data.size());
}
struct Request {
    bool active = false;
    QString method, path, query, type;
    QByteArray body;
};
struct Response {
    bool hasHeaders = false, keep = false;
    QString status, headers;
    QByteArray body;
};
struct Form final : NativeObject {
    Request request;
    Response response;
    QString prefix, suffix, error;
    Form *clone() const override { return new Form(*this); }
    bool reject(const QString &reason) {
        error = reason;
        return false;
    }
    bool ready() {
        error.clear();
        return request.active || reject("请先初始化本地请求");
    }
    bool prepare(Request next) {
        response = {};
        request = {};
        error.clear();
        next.method = next.method.trimmed().toUpper();
        if (next.method != "GET" && next.method != "POST")
            return reject("本地请求方法只接受 GET 或 POST");
        auto singleLine = [](const QString &s) {
            return !s.contains('\r') && !s.contains('\n') && !s.contains(QChar::Null);
        };
        if (next.path.size() > 8192 || !next.path.startsWith('/') || next.path.startsWith("//") ||
            next.path.contains('\\') || next.path.contains('?') || next.path.contains('#') ||
            !singleLine(next.path))
            return reject("请传入以单个 / 开头的相对请求路径，查询串另行传入");
        if (next.query.size() > maxField || next.type.size() > 4096 || !singleLine(next.query) ||
            !singleLine(next.type))
            return reject("本地请求查询串或内容类型无效");
        if ((next.method == "GET" && !next.body.isEmpty()) || next.body.size() > maxBody)
            return reject("仅 POST 支持正文，正文最多 16 MiB");
        next.active = true;
        request = std::move(next);
        return true;
    }
    QString field(int key) {
        if (!ready())
            return {};
        switch (key) {
            case 16:
                return QString::number(request.body.size());
            case 17:
                return request.type;
            case 30:
            case 44:
                return request.path;
            case 32:
                return request.query;
            case 37:
                return request.method;
            default:
                reject("此字段不在本地请求中");
                return {};
        }
    }
    bool headers(const QString &status, const QString &input, bool keep) {
        if (!ready())
            return false;
        if (response.hasHeaders || !response.body.isEmpty())
            return reject("请在写出正文前设置一次回复头");
        if (status.size() > 256 || status.contains('\r') || status.contains('\n') ||
            status.contains(QChar::Null))
            return reject("回复状态必须是单行文本");
        if (input.size() > maxHeader || input.contains(QChar::Null))
            return reject("回复头无效或超过 64 KiB");
        // Store inert presentation metadata only. No connection is opened
        // and no host-specific response directives are evaluated.
        auto lines = QString(input).replace("\r\n", "\n").split('\n');
        bool end = false;
        for (auto &line : lines) {
            if (line.isEmpty()) {
                end = true;
                continue;
            }
            int sep = line.indexOf(':');
            if (end || sep <= 0 || line.contains('\r'))
                return reject("回复头格式无效");
            auto key = line.left(sep).trimmed().toLower();
            static const QSet<QString> allowed{"content-type",     "content-length", "content-language",
                                               "content-encoding", "cache-control",  "pragma",
                                               "expires",          "date",           "last-modified"};
            if (!allowed.contains(key))
                return reject("本地回复只支持内容、语言、时间和缓存信息");
        }
        response.hasHeaders = true;
        response.status = status;
        response.headers = input;
        response.keep = keep;
        return true;
    }
    bool replaceTags(Object **pattern, Array *args) {
        error.clear();
        if (prefix.isEmpty() || suffix.isEmpty())
            return reject("请先设置替换标志");
        if (!pattern || !args || !args->managed || args->make || args->dims.size() != 1 ||
            args->data.empty() || args->data.size() > 512 || args->data.size() % 2)
            return reject("需要成对的变量名称和替换数据");
        auto value = formText(*pattern);
        if (value.size() > maxField)
            return reject("模板过长");
        // The SDK performs one substitution per supplied pair, in order.
        // A later pair can therefore match text inserted by an earlier one.
        int budget = 32 * maxField;
        for (size_t i = 0; i < args->data.size(); i += 2) {
            auto name = formText(args->data[i].object);
            auto insertion = formText(args->data[i + 1].object);
            if (name.isEmpty() || name.size() > 1024 || insertion.size() > maxField)
                return reject("模板变量或替换值无效");
            if ((budget -= value.size() + insertion.size()) < 0)
                return reject("模板替换超出容量限制");
            auto tag = prefix + name + suffix;
            auto pos = value.indexOf(tag);
            if (pos < 0)
                continue;
            if (value.size() - tag.size() + insertion.size() > maxField)
                return reject("模板替换结果过长");
            value.replace(pos, tag.size(), insertion);
        }
        replace(pattern, value);
        return true;
    }
};
struct Reserved final : NativeObject {
    Reserved *clone() const override { return new Reserved; }
};
int nibble(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
QByteArray encodeField(const QByteArray &s, uchar join) {
    constexpr char hex[] = "0123456789ABCDEF";
    QByteArray out;
    out.reserve(s.size());
    for (uchar c : s) {
        if (c == ' ' && join && join != '%')
            out += char(join);
        else if (c != join && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                               c == '-' || c == '_' || c == '.'))
            out += char(c);
        else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}
QByteArray decodeField(const QByteArray &s, uchar join) {
    QByteArray out;
    out.reserve(s.size());
    for (int p = 0; p < s.size(); ++p) {
        uchar c = s[p];
        if (c == '%' && p + 2 < s.size()) {
            int a = nibble(s[p + 1]), b = nibble(s[p + 2]);
            if (a >= 0 && b >= 0) {
                out += char(a * 16 + b);
                p += 2;
                continue;
            }
        }
        out += c == join && join && join != '%' ? ' ' : char(c);
    }
    return out;
}
} // namespace

extern "C" {
Object *e_webform_new() {
    return new Form;
}
Object *e_webform_reserved() {
    return new Reserved;
}
i32 e_webform_prepare(Form *o, Object *method, Object *path, Object *query, Object *type, Object *body) {
    return o->prepare(
        {false, formText(method), formText(path), formText(query), formText(type), bytes(body)});
}
Object *e_webform_field(Form *o, i32 key) {
    return text(o->field(key));
}
Object *e_webform_body(Form *o) {
    if (!o->ready() || o->request.method != "POST")
        return text("");
    auto &s = o->request.body;
    for (auto item : o->request.type.toLower().split(';')) {
        if (item.section('=', 0, 0).trimmed() != "charset")
            continue;
        auto charset = item.section('=', 1).trimmed().remove('"');
        if (charset == "utf-8" || charset == "utf8")
            return text(QString::fromUtf8(s.constData(), s.size()));
        if (charset != "gb2312" && charset != "gbk" && charset != "gb18030" && charset != "us-ascii") {
            o->reject("不支持该正文字符集，请使用读取字节集");
            return text("");
        }
    }
    return fromAnsi(s);
}
Object *e_webform_data(Form *o, i32 response, i32 limit) {
    if (!o->ready())
        return new Text({});
    if (response)
        return new Text(o->response.body);
    if (limit < 0) {
        o->reject("读取大小不能为负");
        return new Text({});
    }
    return new Text(o->request.body.left(limit));
}
i32 e_webform_write(Form *o, Object *data) {
    if (!o->ready())
        return 0;
    auto raw = bytes(data);
    if (raw.size() > maxBody - o->response.body.size())
        return o->reject("本地回复不能超过 16 MiB");
    o->response.body += raw;
    return 1;
}
i32 e_webform_headers(Form *o, Object *status, Object *headers, i32 keep) {
    return o->headers(formText(status), formText(headers), keep != 0);
}
i32 e_webform_response(Form *o, Object **status, Object **headers, quint8 *keep) {
    if (!o->ready() || !o->response.hasHeaders)
        return 0;
    replace(status, o->response.status);
    replace(headers, o->response.headers);
    if (keep)
        *keep = o->response.keep;
    return 1;
}
Object *e_webform_codec(Form *o, Object *value, i32 separator, i32 encode) {
    o->error.clear();
    auto s = ansiBytes(value);
    if (separator < 0 || separator > 255 || s.size() > (encode ? 1 : 3) * maxField) {
        o->reject("表单文本过长或连接符无效");
        return text("");
    }
    return fromAnsi(encode ? encodeField(s, uchar(separator)) : decodeField(s, uchar(separator)));
}
Object *e_webform_value(Form *o, Object *value, Object *key, i32 delimiter) {
    o->error.clear();
    auto data = ansiBytes(value), name = ansiBytes(key);
    if (data.size() > 3 * maxField || name.size() > maxField || delimiter < 1 || delimiter > 255) {
        o->reject("表单文本过长或分割字符无效");
        return text("");
    }
    for (int start = 0; start < data.size();) {
        int end = data.indexOf(char(delimiter), start);
        if (end < 0)
            end = data.size();
        int p = start + name.size();
        if (p < end && data.at(p) == '=' &&
            !std::memcmp(data.constData() + start, name.constData(), size_t(name.size())))
            return fromAnsi(data.mid(p + 1, end - p - 1));
        start = end + 1;
    }
    return text("");
}
i32 e_webform_set_tags(Form *o, Object *prefix, Object *suffix) {
    o->error.clear();
    auto a = formText(prefix), b = formText(suffix);
    if (a.isEmpty() || b.isEmpty() || a.size() > 1024 || b.size() > 1024)
        return o->reject("替换标志为空或过长");
    o->prefix = a;
    o->suffix = b;
    return 1;
}
i32 e_webform_tags(Form *o, Object **prefix, Object **suffix) {
    o->error.clear();
    replace(prefix, o->prefix);
    replace(suffix, o->suffix);
    return !o->prefix.isEmpty() && !o->suffix.isEmpty();
}
i32 e_webform_template(Form *o, Object **pattern, Array *args) {
    return o->replaceTags(pattern, args);
}
i32 e_webform_diagnostic(Form *o, Object *message) {
    return o->reject(str(message).left(4096));
}
Object *e_webform_error(Form *o) {
    return text(o->error);
}
}
} // namespace e::rt::webform
