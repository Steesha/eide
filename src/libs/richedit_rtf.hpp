#pragma once
#include <QtCore>
#include "drawing.hpp"
#include "../rt.hpp"
#include <optional>

// RTF is parsed into inert text runs. No object data, scripts, links,
// external pictures or embedded document converters are instantiated.
namespace e::rt::rtf {
constexpr int maxBytes = 16 * 1024 * 1024, maxRuns = 250000, maxParagraphs = 131072;
struct Character {
    QString face = "宋体";
    int size = 9, offset = 0, effects = 0, color = defaultColor;
    bool operator==(const Character &c) const {
        return face == c.face && size == c.size && offset == c.offset && effects == c.effects &&
               color == c.color;
    }
    QVariant result() const { return QVariantList{face, size, offset, effects, color}; }
};
struct Paragraph {
    bool bullet = false;
    int first = 0, other = 0, right = 0, align = 1;
    QVariant result() const { return QVariantList{bullet, first, other, right, align}; }
};
struct Run {
    Character font;
    QString text;
};
struct Block {
    Paragraph paragraph;
    QVector<Run> runs;
};
struct Document {
    QVector<Block> blocks{Block{}};
    QString plain() const {
        QString text;
        for (int i = 0; i < blocks.size(); ++i) {
            if (i)
                text += "\r\n";
            for (const auto &run : blocks[i].runs)
                text += run.text;
        }
        return text;
    }
};
inline QString normalized(QString s) {
    s.replace("\r\n", "\n");
    return s.replace('\r', '\n')
        .replace(QChar::ParagraphSeparator, '\n')
        .replace(QChar::LineSeparator, '\n');
}
inline Document plainDocument(const QString &input, const Character &font) {
    Document result;
    auto parts = normalized(input).split('\n');
    result.blocks.resize(parts.size());
    for (int i = 0; i < parts.size(); ++i)
        result.blocks[i].runs.append(Run{font, parts[i]});
    return result;
}

class Parser {
    enum Destination { TextBody, Fonts, Colors, Ignore };
    struct State {
        Character font;
        Paragraph para;
        Destination dest = TextBody;
        int fontId = 0, skip = 1, codepage = 936, left = 0;
        bool starred = false;
    };
    const QByteArray &data;
    State state;
    QVector<State> stack;
    Character defaults;
    Document result;
    QHash<int, QString> faces;
    QVector<int> colors;
    QString fontName;
    int pos = 0, runCount = 0, pending = 0, rgb = 0, defaultId = 0;
    bool good = true;
    QByteArray literal;
    void flush() {
        if (literal.isEmpty())
            return;
        if (state.dest != Ignore) {
            auto codec = QTextCodec::codecForName("CP" + QByteArray::number(state.codepage));
            if (state.codepage == 65001)
                codec = QTextCodec::codecForName("UTF-8");
            if (state.codepage == 936 || !codec)
                codec = QTextCodec::codecForName("GB18030");
            append(codec->toUnicode(literal));
        }
        literal.clear();
    }
    void append(const QString &text) {
        if (text.isEmpty() || state.dest == Ignore)
            return;
        if (state.dest == Colors) {
            for (auto ch : text)
                if (ch == ';') {
                    if (colors.size() >= 4096) {
                        good = false;
                        return;
                    }
                    colors.append(colors.isEmpty() ? defaultColor : rgb);
                    rgb = 0;
                }
            return;
        }
        if (state.dest == Fonts) {
            for (auto ch : text) {
                if (ch == ';') {
                    auto face = fontName.trimmed();
                    if (!face.isEmpty()) {
                        if (faces.size() >= 4096) {
                            good = false;
                            return;
                        }
                        faces[state.fontId] = face;
                        if (state.fontId == defaultId)
                            defaults.face = face;
                    }
                    fontName.clear();
                } else if (fontName.size() < 128)
                    fontName += ch;
            }
            return;
        }
        auto &block = result.blocks.last();
        block.paragraph = state.para;
        auto &runs = block.runs;
        auto style = state.font;
        style.face = faces.value(state.fontId, style.face);
        if (!runs.isEmpty() && runs.last().font == style)
            runs.last().text += text;
        else {
            if (++runCount > maxRuns) {
                good = false;
                return;
            }
            runs.append(Run{style, text});
        }
    }
    void literalByte(char c) {
        if (pending)
            --pending;
        else if (state.dest != Ignore)
            literal += c;
    }
    void line() {
        if (state.dest != TextBody)
            return;
        if (result.blocks.size() >= maxParagraphs) {
            good = false;
            return;
        }
        result.blocks.last().paragraph = state.para;
        result.blocks.append(Block{state.para, {}});
    }
    void command(const QByteArray &tag, int arg, bool numbered) {
        if (tag == "bin") {
            if (!numbered || arg < 0 || arg > data.size() - pos)
                good = false;
            else
                pos += arg;
            return;
        }
        if (state.dest == Ignore)
            return;
        if (tag == "pn" || tag == "pntext" || tag == "listtext") {
            if (!stack.isEmpty())
                stack.last().para.bullet = true;
            state.dest = Ignore;
            return;
        }
        static const QSet<QByteArray> ignored{
            "stylesheet",        "info",      "object",    "objdata",  "pict",
            "nonshppict",        "shppict",   "shp",       "filetbl",  "listtable",
            "listoverridetable", "generator", "datastore", "xmlnstbl", "themedata",
            "datafield",         "fldinst",   "header",    "footer",   "headerl",
            "headerr",           "footerl",   "footerr",   "footnote", "annotation"};
        if (state.starred || ignored.contains(tag)) {
            state.dest = Ignore;
            return;
        }
        if (tag == "fonttbl") {
            state.dest = Fonts;
            return;
        }
        if (tag == "colortbl") {
            state.dest = Colors;
            return;
        }
        if (tag == "ansicpg" && numbered) {
            state.codepage = arg;
            return;
        }
        if (tag == "deff") {
            state.fontId = defaultId = arg;
            return;
        }
        if (tag == "uc") {
            state.skip = qBound(0, arg, 32);
            return;
        }
        if (tag == "u" && numbered) {
            append(QString(QChar(quint16(arg))));
            pending = state.skip;
            return;
        }
        if (tag == "f") {
            state.fontId = arg;
            return;
        }
        if (state.dest == Colors) {
            int n = qBound(0, arg, 255);
            if (tag == "red")
                rgb = (rgb & 0xffff00) | n;
            if (tag == "green")
                rgb = (rgb & 0xff00ff) | (n << 8);
            if (tag == "blue")
                rgb = (rgb & 0x00ffff) | (n << 16);
            return;
        }
        if (state.dest != TextBody)
            return;
        auto &f = state.font;
        auto &p = state.para;
        int points = qBound(-32768, arg / 20, 32768);
        if (tag == "par" || tag == "line")
            line();
        else if (tag == "tab")
            append("\t");
        else if (tag == "emdash")
            append("—");
        else if (tag == "endash")
            append("–");
        else if (tag == "bullet")
            append("•");
        else if (tag == "lquote")
            append("‘");
        else if (tag == "rquote")
            append("’");
        else if (tag == "ldblquote")
            append("“");
        else if (tag == "rdblquote")
            append("”");
        else if (tag == "plain") {
            f = defaults;
            state.fontId = defaultId;
        } else if (tag == "fs")
            f.size = qBound(1, arg / 2, 1024);
        else if (tag == "cf")
            f.color = colors.value(arg, defaultColor);
        else if (tag == "up" || tag == "dn")
            f.offset = (tag == "up" ? 1 : -1) * (numbered ? qBound(0, arg / 2, 1024) : 3);
        else if (tag == "super")
            f.offset = 3;
        else if (tag == "sub")
            f.offset = -3;
        else if (tag == "nosupersub")
            f.offset = 0;
        else if (tag == "ulnone")
            f.effects &= ~4;
        else if (tag == "b" || tag == "i" || tag == "ul" || tag == "strike" || tag == "protect") {
            int bit = tag == "b" ? 1 : tag == "i" ? 2 : tag == "ul" ? 4 : tag == "strike" ? 8 : 16;
            if (!numbered || arg)
                f.effects |= bit;
            else
                f.effects &= ~bit;
        } else if (tag == "pard") {
            p = {};
            state.left = 0;
        } else if (tag == "ql")
            p.align = 1;
        else if (tag == "qc")
            p.align = 2;
        else if (tag == "qr")
            p.align = 3;
        else if (tag == "li") {
            state.left = points;
            p.first = points - p.other;
        } else if (tag == "fi") {
            p.other = -points;
            p.first = state.left + points;
        } else if (tag == "ri")
            p.right = points;
        else if (tag == "ls")
            p.bullet = arg > 0;
    }
    static bool alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    static int hex(char c) {
        if (digit(c))
            return c - '0';
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        return -1;
    }
    void control() {
        if (pos >= data.size()) {
            good = false;
            return;
        }
        char c = data.at(pos++);
        if (c == '\'') {
            if (data.size() - pos < 2) {
                good = false;
                return;
            }
            int a = hex(data[pos]), b = hex(data[pos + 1]);
            if (a < 0 || b < 0) {
                good = false;
                return;
            }
            pos += 2;
            return literalByte(char(a * 16 + b));
        }
        if (c == '{' || c == '}' || c == '\\')
            return literalByte(c);
        flush();
        if (c == '*') {
            state.starred = true;
            return;
        }
        if (c == '~' || c == '_' || c == '-') {
            if (pending)
                --pending;
            else if (c != '-')
                append(c == '~' ? QString(QChar(160)) : QString("-"));
            return;
        }
        if (!alpha(c))
            return;
        int begin = pos - 1;
        while (pos < data.size() && alpha(data[pos]))
            ++pos;
        if (pos - begin > 64) {
            good = false;
            return;
        }
        auto tag = data.mid(begin, pos - begin);
        bool negative = pos < data.size() && data[pos] == '-';
        if (negative)
            ++pos;
        bool numbered = pos < data.size() && digit(data[pos]);
        int arg = 0;
        while (pos < data.size() && digit(data[pos])) {
            if (arg < 100000000)
                arg = arg * 10 + int(data[pos] - '0');
            ++pos;
        }
        if (pos < data.size() && data[pos] == ' ')
            ++pos;
        command(tag, negative ? -arg : arg, numbered);
    }

public:
    Parser(const QByteArray &raw, const Character &font) : data(raw), defaults(font) { state.font = font; }
    std::optional<Document> parse() {
        if (!data.startsWith("{\\rtf") || data.size() > maxBytes)
            return {};
        while (good && pos < data.size()) {
            char c = data.at(pos++);
            if (c == '{') {
                flush();
                if (stack.size() >= 128)
                    return {};
                stack.append(state);
                pending = 0;
            } else if (c == '}') {
                flush();
                if (stack.isEmpty())
                    return {};
                state = stack.takeLast();
                pending = 0;
                if (stack.isEmpty())
                    break;
            } else if (c == '\\')
                control();
            else if (c != '\r' && c != '\n') {
                literalByte(c);
                // In an ANSI Chinese stream the trailing byte of a double-byte
                // character can itself be a brace or a backslash.
                if (state.codepage == 936 && uchar(c) >= 0x81 && uchar(c) <= 0xfe && pos < data.size() &&
                    uchar(data[pos]) >= 0x40 && uchar(data[pos]) != 0x7f)
                    literalByte(data[pos++]);
            }
        }
        if (!good || !stack.isEmpty())
            return {};
        return std::move(result);
    }
};

inline QByteArray escaped(const QString &s) {
    QByteArray out;
    for (QChar ch : s) {
        auto value = ch.unicode();
        if (ch == '\\' || ch == '{' || ch == '}')
            out += '\\';
        if (ch == '\t')
            out += "\\tab ";
        else if (ch == '\n' || ch == '\r')
            out += "\\line ";
        else if (value >= 32 && value < 127)
            out += char(value);
        else
            out += "\\u" + QByteArray::number(qint16(value)) + '?';
        if (out.size() > maxBytes)
            return {};
    }
    return out;
}
inline QByteArray encode(const Document &doc, const Character &defaults) {
    QVector<QString> fonts{defaults.face};
    QVector<int> colors{defaultColor};
    QHash<QString, int> fontMap{{defaults.face, 0}};
    QHash<int, int> colorMap{{defaultColor, 0}};
    for (const auto &block : doc.blocks)
        for (const auto &run : block.runs) {
            auto &c = run.font;
            if (!fontMap.contains(c.face)) {
                if (fonts.size() >= 4096)
                    return {};
                fontMap[c.face] = fonts.size();
                fonts.append(c.face);
            }
            if (!colorMap.contains(c.color)) {
                if (colors.size() >= 4096)
                    return {};
                colorMap[c.color] = colors.size();
                colors.append(c.color);
            }
        }
    QByteArray out = "{\\rtf1\\ansi\\ansicpg936\\deff0\\uc1{\\fonttbl";
    auto add = [&](const char *tag, int v) {
        out += '\\';
        out += tag;
        out += QByteArray::number(v);
    };
    for (int i = 0; i < fonts.size(); ++i) {
        out += '{';
        add("f", i);
        out += "\\fnil\\fcharset134 ";
        auto name = fonts[i].left(128);
        out += escaped(name.remove(';'));
        out += ";}";
    }
    out += "}{\\colortbl;";
    for (int i = 1; i < colors.size(); ++i) {
        int n = colors[i];
        add("red", n & 255);
        add("green", (n >> 8) & 255);
        add("blue", (n >> 16) & 255);
        out += ';';
    }
    out += '}';
    bool first = true;
    for (const auto &block : doc.blocks) {
        const auto &p = block.paragraph;
        if (!first)
            out += "\\par\r\n";
        first = false;
        out += "\\pard";
        out += p.align == 2 ? "\\qc" : p.align == 3 ? "\\qr" : "\\ql";
        add("li", 20 * (p.first + p.other));
        add("fi", -20 * p.other);
        add("ri", 20 * p.right);
        if (p.bullet)
            out += "{\\*\\pn\\pnlvlblt{\\pntxtb\\u8226?}}";
        for (const auto &run : block.runs) {
            auto &c = run.font;
            out += "{\\plain";
            add("f", fontMap.value(c.face));
            add("fs", 2 * c.size);
            add("cf", colorMap.value(c.color));
            if (c.effects & 1)
                out += "\\b";
            if (c.effects & 2)
                out += "\\i";
            if (c.effects & 4)
                out += "\\ul";
            if (c.effects & 8)
                out += "\\strike";
            if (c.effects & 16)
                out += "\\protect";
            if (c.offset)
                add(c.offset < 0 ? "dn" : "up", qAbs(c.offset) * 2);
            auto content = escaped(run.text);
            if (!run.text.isEmpty() && content.isEmpty())
                return {};
            out += ' ';
            out += content;
            out += '}';
            if (out.size() > maxBytes)
                return {};
        }
    }
    out += '}';
    return out;
}
} // namespace e::rt::rtf
