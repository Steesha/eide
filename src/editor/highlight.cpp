#include "editor/view.hpp"
#include "edit_language.hpp"
#include "native_source.hpp"

namespace e::ide {
namespace {
struct Part {
    int start, n;
    QColor color;
};
QVector<Part> colors(const Str &s, const CompletionIndex *symbols) {
    using K = TokenKind;
    auto tokens = Lexer(s).all();
    QVector<Part> result;
    K previous = K::End;
    for (int i = 0; i < tokens.size(); ++i) {
        auto &t = tokens[i];
        QColor color;
        switch (t.kind) {
            case K::LeftParen:
            case K::RightParen:
            case K::Comma:
            case K::LeftBracket:
            case K::RightBracket:
            case K::Operator:
            case K::Boolean:
                color = QColor("#000080");
                break;
            case K::Directive:
                color = QColor("#0000ff");
                break;
            case K::Text:
            case K::Date:
                color = QColor("#008080");
                break;
            case K::Comment:
                color = QColor("#008000");
                break;
            case K::Preprocessor:
            case K::Hash:
            case K::Ampersand:
                color = QColor("#ad0093");
                break;
            case K::Invalid:
                color = QColor("#cc0000");
                break;
            case K::Number:
                color = QColor("#800000");
                break;
            case K::Identifier: {
                int j = i + 1;
                while (j < tokens.size() && tokens[j].kind == K::Space)
                    ++j;
                if (previous == K::Hash || previous == K::Ampersand)
                    color = QColor("#ad0093");
                else if ((j < tokens.size() && tokens[j].kind == K::LeftParen) ||
                         (symbols && previous == K::End && symbols->isCommand(t.spelling)))
                    color = QStringList{"返回", "到循环尾", "跳出循环", "结束"}.contains(t.spelling)
                                ? QColor("#0000ff")
                                : QColor("#800000");
                break;
            }
            default:
                break;
        }
        if (color.isValid())
            result.append({t.offset, t.length, color});
        if (!t.trivia())
            previous = t.kind;
    }
    return result;
}
} // namespace
QVector<QTextLayout::FormatRange> formatsFor(const Str &text, const CompletionIndex *symbols) {
    QVector<QTextLayout::FormatRange> formats;
    for (const auto &part : colors(text, symbols)) {
        QTextCharFormat fmt;
        fmt.setForeground(part.color);
        formats.append({part.start, part.n, fmt});
    }
    return formats;
}

Highlight::Highlight(QTextDocument *d, const CompletionIndex *index, const Str &path)
    : QSyntaxHighlighter(d), symbols(index), file(path), native(nativeSourceFile(path)) {
}
void Highlight::highlightBlock(const Str &text) {
    if (native) {
        // Keep C++ whitespace, punctuation and string literals untouched.
        static const QRegularExpression parts(
            R"cpp((//.*|/\*)|("(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*')|(\b(?:auto|bool|break|case|char|class|const|constexpr|continue|default|double|else|enum|explicit|extern|false|float|for|if|inline|int|namespace|new|nullptr|return|static|struct|switch|template|true|using|void|while|i32|i64)\b)|(\be_[a-zA-Z_0-9]+)|(\b(?:0x[\da-fA-F]+|\d+)\b)|(#\w+))cpp");
        int pos = 0;
        bool comment = previousBlockState() == 1;
        setCurrentBlockState(0);
        while (pos < text.size() || comment) {
            if (comment) {
                auto end = text.indexOf("*/", pos);
                setFormat(pos, (end < 0 ? text.size() : end + 2) - pos, QColor("#008000"));
                if (end < 0) {
                    setCurrentBlockState(1);
                    break;
                }
                pos = end + 2;
                comment = false;
                continue;
            }
            const auto token = parts.match(text, pos);
            if (!token.hasMatch())
                break;
            pos = token.capturedEnd();
            if (token.captured(1) == "/*")
                comment = true;
            auto color = token.capturedStart(1) >= 0                                  ? "#008000"
                         : token.capturedStart(2) >= 0                                ? "#008080"
                         : token.capturedStart(4) >= 0 || token.capturedStart(5) >= 0 ? "#990000"
                                                                                      : "#0000cc";
            setFormat(token.capturedStart(), token.capturedLength(), QColor(color));
        }
        return;
    }
    Line l;
    if (!source && table::declarationRow(text, l)) {
        setFormat(0, text.size(), Qt::transparent);
        setCurrentBlockState(int(qHash(l.directive) & 0x7fffffff));
    } else {
        if (symbols && symbols->excluded(file, currentBlock().blockNumber() + 1))
            setFormat(0, text.size(), QColor("#939393"));
        else
            for (auto &p : formatsFor(text, symbols))
                setFormat(p.start, p.length, p.format);
        if (!source) {
            int indent = 0;
            while (indent < text.size() && text.at(indent).isSpace())
                ++indent;
            if (text.midRef(indent, 4) == ".禁用 ") {
                int start = indent;
                indent += 4;
                while (indent < text.size() && text.at(indent).isSpace())
                    ++indent;
                setFormat(start, indent - start, Qt::transparent);
                setFormat(indent, text.size() - indent, QColor("#008000"));
            }
            auto token = Lexer(text.mid(indent)).next();
            if (token.kind == TokenKind::Directive && token.spelling.size() > 1 &&
                EditLanguage::flow(token.spelling.mid(1))) {
                QTextCharFormat gap;
                gap.setForeground(Qt::transparent);
                setFormat(indent, 1, gap);
                if (token.spelling == ".判断开始") {
                    gap.setFontPointSize(1);
                    setFormat(indent + 3, 2, gap);
                }
            }
        }
        setCurrentBlockState(0);
    }
}
} // namespace e::ide
