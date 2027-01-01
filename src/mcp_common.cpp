#include "mcp_common.hpp"
#include <QCryptographicHash>

namespace e::mcp {
Bytes compact(const Json &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}
bool HttpEndpoint::valid() const {
    static const QRegularExpression key(R"(\A[0-9a-f]{32}\z)");
    return port >= 1024 && port <= 65535 && key.match(token).hasMatch();
}
Str HttpEndpoint::host() const {
    return "127.0.0.1:" + Str::number(port);
}
Str HttpEndpoint::path() const {
    return "/mcp/" + token;
}
Str HttpEndpoint::url() const {
    return "http://" + host() + path();
}
Str version(const Bytes &bytes) {
    return Str::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
Str sourceVersion(const Str &project, const Str &file, const Bytes &bytes) {
    // The active tab or even the sharing window may change between read and
    // edit. Identical source in a different tab must not satisfy that edit.
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(project.toUtf8());
    hash.addData("\0", 1);
    hash.addData(file.toUtf8());
    hash.addData("\0", 1);
    hash.addData(bytes);
    return Str::fromLatin1(hash.result().toHex());
}
const QRegularExpression &connectionName() {
    static const QRegularExpression valid(R"(\A(?!--)[\p{L}\p{N}_-]{1,40}\z)");
    return valid;
}
Str channel(const Str &name) {
    require(connectionName().match(name).hasMatch(),
            "MCP 连接名请用 1 到 40 个汉字、字母、数字、短横线或下划线，不能以 -- 开头");
    return "ecc-mcp-" +
           version((QDir::homePath() + "/" + name).normalized(Str::NormalizationForm_C).toUtf8()).left(24);
}
Str sourceText(const Bytes &bytes) {
    return utf8(bytes).replace("\r\n", "\n").replace('\r', '\n');
}
Bytes applyEdit(const Bytes &original, const Edit &edit) {
    // Positions refer to LF-normalized UTF-16. Splice the original string so
    // even mixed line endings outside the replacement survive unchanged.
    auto raw = utf8(original);
    int pos = 0;
    auto advance = [&](int count) {
        while (count-- > 0) {
            if (raw.at(pos++) == '\r' && pos < raw.size() && raw.at(pos) == '\n')
                ++pos;
        }
        return pos;
    };
    const int start = advance(edit.start);
    const int end = advance(edit.length);
    auto value = edit.replacement;
    if (value.contains('\n')) {
        int lineEnd = start;
        while (lineEnd < raw.size() && raw.at(lineEnd) != '\r' && raw.at(lineEnd) != '\n')
            ++lineEnd;
        if (lineEnd == raw.size()) {
            lineEnd = qMax(raw.lastIndexOf('\r'), raw.lastIndexOf('\n'));
            if (lineEnd > 0 && raw.at(lineEnd) == '\n' && raw.at(lineEnd - 1) == '\r')
                --lineEnd;
        }
        if (lineEnd >= 0 && raw.at(lineEnd) == '\r')
            value.replace("\n", raw.mid(lineEnd, 2) == "\r\n" ? "\r\n" : "\r");
    }
    raw.replace(start, end - start, value);
    return (original.startsWith("\xef\xbb\xbf") ? Bytes("\xef\xbb\xbf") : Bytes{}) + raw.toUtf8();
}
int position(const Str &source, int line, int column) {
    require(line >= 1 && column >= 1, "行号和列号从 1 开始");
    int start = 0;
    for (int n = 1; n < line; ++n) {
        start = source.indexOf('\n', start) + 1;
        require(start, "行号超出源码范围");
    }
    int end = source.indexOf('\n', start);
    if (end < 0)
        end = source.size();
    require(column - 1 <= end - start, "列号超出该行范围");
    const int pos = start + column - 1;
    require(pos == source.size() || !source.at(pos).isLowSurrogate(), "列号不能位于 UTF-16 代理对中间");
    return pos;
}
Edit replacement(const Str &project, const Str &file, const Bytes &source, const Json &args) {
    require(args["version"].toString() == sourceVersion(project, file, source),
            "工程、文件或源码版本已变化，请重新读取再编辑");
    require(args["oldText"].isString() && args["newText"].isString(), "编辑需要 oldText 和 newText");
    auto normal = [](Str s) {
        require(!s.contains(QChar::Null) && Str::fromUtf8(s.toUtf8()) == s,
                "编辑文本必须是有效的 UTF-8 文本");
        return s.replace("\r\n", "\n").replace('\r', '\n');
    };
    auto text = sourceText(source);
    const auto oldText = normal(args["oldText"].toString()), newText = normal(args["newText"].toString());
    int start = 0;
    if (args.contains("line") || args.contains("column")) {
        start = position(text, args["line"].toInt(), args["column"].toInt(1));
        require(text.mid(start, oldText.size()) == oldText, "指定位置的原文不匹配");
    } else if (!oldText.isEmpty()) {
        start = text.indexOf(oldText);
        require(start >= 0, "源码中未找到指定原文");
        require(text.indexOf(oldText, start + 1) < 0, "原文出现多次，请指定起始行和列");
    } else
        require(text.isEmpty(), "插入文本请指定起始行和列");
    return {start, oldText.size(), newText};
}
Str member(const Project &p, const Json &args, const Json &state, bool forms) {
    auto file = args.value("file").toString(state.value("file").toString());
    auto files = p.editableSources();
    if (file.isEmpty() && files.size() == 1)
        file = files.first();
    require(!file.isEmpty(), "请先用 eyuyan_project 选择源码文件");
    require(files.contains(file) || (forms && p.paths("窗口").contains(file)),
            "未找到可访问的工程成员 " + file);
    return file;
}
Json readSource(const Project &p, const Str &file, const Json &args, const Str &scope) {
    const auto data = p.files.value(file);
    const auto source = sourceText(data);
    int line = args["line"].toInt(1), column = args["column"].toInt(1);
    int pos = position(source, line, column);
    const int count = args["count"].toInt(120);
    require(count >= 1 && count <= 500, "每次可读取 1 到 500 行");
    int end = pos;
    for (int i = 0; i < count && end < source.size(); ++i) {
        int next = source.indexOf('\n', end);
        end = next < 0 ? source.size() : next + 1;
    }
    end = pos + qMin(32768, end - pos);
    if (end < source.size() && source.at(end).isLowSurrogate())
        --end;
    auto fragment = source.mid(pos, end - pos);
    Json result{{"file", file},     {"version", sourceVersion(scope, file, data)},
                {"text", fragment}, {"line", line},
                {"column", column}, {"totalLines", source.count('\n') + 1}};
    if (end < source.size()) {
        const int n = fragment.count('\n');
        result["nextLine"] = line + n;
        result["nextColumn"] = n ? fragment.size() - fragment.lastIndexOf('\n') : column + fragment.size();
    }
    return result;
}
Json overview(const Project &p, bool canWrite) {
    return {{"name", p.index["名称"]},
            {"kind", p.index["类型"]},
            {"writable", canWrite},
            {"sources", List::fromStringList(p.editableSources())},
            {"forms", List::fromStringList(p.paths("窗口"))},
            {"libraries", List::fromStringList(p.paths("支持库"))},
            {"resourceCount", p.localResources().size()}};
}
Json pack(const Project &p) {
    Json files;
    qint64 total = 0;
    for (auto it = p.files.cbegin(); it != p.files.cend(); ++it) {
        total += it.value().size();
        require(total < snapshotLimit * 3 / 4, "工程资源超出 IDE 传输上限，请使用磁盘工程路径");
        files[it.key()] = Str::fromLatin1(it.value().toBase64());
    }
    return {{"index", p.index}, {"files", files}, {"root", p.root}, {"entry", p.entryPath}};
}
Project unpack(const Json &snapshot) {
    Project p;
    p.index = snapshot["index"].toObject();
    p.root = snapshot["root"].toString();
    p.entryPath = snapshot["entry"].toString();
    const auto files = snapshot["files"].toObject();
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        auto data =
            Bytes::fromBase64Encoding(it.value().toString().toLatin1(), Bytes::AbortOnBase64DecodingErrors);
        require(it.value().isString() && data, "IDE 工程数据无效");
        p.files[it.key()] = std::move(data.decoded);
    }
    p.validate();
    return p;
}
} // namespace e::mcp
