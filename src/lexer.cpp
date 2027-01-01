#include "lexer.hpp"

namespace e {
namespace {
using K = TokenKind;

Str canonical(const Str &raw) {
    static const QMap<Str, Str> symbols{
        {"（", "("},  {"）", ")"},    {"，", ","},   {"．", "."},   {"［", "["},   {"］", "]"},
        {"｛", "{"},  {"｝", "}"},    {"＃", "#"},   {"＆", "&"},   {"*", "×"},    {"＊", "×"},
        {"/", "÷"},   {"／", "÷"},    {"＼", "\\"},  {"%", "％"},   {"+", "＋"},   {"-", "－"},
        {"=", "＝"},  {"==", "＝"},   {"!=", "≠"},   {"<>", "≠"},   {"＜＞", "≠"}, {">", "＞"},
        {"<", "＜"},  {"<=", "≤"},    {">=", "≥"},   {"＜＝", "≤"}, {"＞＝", "≥"}, {"&&", "且"},
        {"||", "或"}, {"并且", "且"}, {"或者", "或"}};
    return symbols.value(raw, raw);
}
K punctuation(const Str &s) {
    static const QMap<Str, K> kinds{{"(", K::LeftParen},    {")", K::RightParen}, {"[", K::LeftBracket},
                                    {"]", K::RightBracket}, {"{", K::LeftBrace},  {"}", K::RightBrace},
                                    {",", K::Comma},        {".", K::Dot},        {"#", K::Hash},
                                    {"&", K::Ampersand}};
    if (s.size() == 1 && Str("＋－×÷\\％＝≠＜＞≤≥≈且或").contains(s))
        return K::Operator;
    return kinds.value(s, K::Other);
}
bool newline(QChar c) {
    return c == '\r' || c == '\n';
}
bool dot(QChar c) {
    return c == '.' || c == QChar(0xff0e);
}
bool sign(QChar c) {
    return c == '-' || c == '+' || c == QChar(0xff0b) || c == QChar(0xff0d);
}
} // namespace
const QMap<Str, Str> &preprocessorKeywords() {
    static const QMap<Str, Str> words{
        {"define", "define"},     {"定义", "define"},    {"undef", "undef"},    {"取消定义", "undef"},
        {"撤销定义", "undef"},    {"ifdef", "ifdef"},    {"如果定义", "ifdef"}, {"ifndef", "ifndef"},
        {"如果未定义", "ifndef"}, {"if", "if"},          {"如果", "if"},        {"elif", "elif"},
        {"否则如果", "elif"},     {"否则若", "elif"},    {"else", "else"},      {"否则", "else"},
        {"endif", "endif"},       {"如果结束", "endif"}, {"结束如果", "endif"}, {"error", "error"},
        {"错误", "error"}};
    return words;
}
Str Token::kindName(K kind) {
    static const QStringList names{"End",          "Invalid",    "Space",      "Newline",     "Comment",
                                   "Directive",    "Identifier", "Number",     "Text",        "Boolean",
                                   "Date",         "Operator",   "LeftParen",  "RightParen",  "LeftBracket",
                                   "RightBracket", "LeftBrace",  "RightBrace", "Comma",       "Dot",
                                   "Hash",         "Ampersand",  "Other",      "Preprocessor"};
    return names.value(static_cast<int>(kind));
}
QChar Lexer::peek(int delta) const {
    return pos + delta < source.size() ? source.at(pos + delta) : QChar();
}
int Lexer::identifierLength(int i) const {
    if (i >= source.size())
        return 0;
    auto c = source.at(i);
    if (c.isHighSurrogate() && i + 1 < source.size() && source.at(i + 1).isLowSurrogate()) {
        auto scalar = QChar::surrogateToUcs4(c, source.at(i + 1));
        return QChar::isLetterOrNumber(scalar) ? 2 : 0;
    }
    return c.isLetterOrNumber() || c == '_' || c == '$' || c.category() == QChar::Mark_NonSpacing ? 1 : 0;
}
Token Lexer::next() {
    Token t;
    t.offset = pos;
    t.line = row;
    t.column = pos - begin + 1;
    t.byteOffset = byte;
    if (pos >= source.size())
        return t;
    auto c = peek();
    auto &k = t.kind;
    if (newline(c)) {
        ++pos;
        if (c == '\r' && peek() == '\n')
            ++pos;
        k = K::Newline;
        ++row;
        begin = pos;
        first = true;
    } else if (c.isSpace() || (pos == 0 && c == QChar(0xfeff))) {
        ++pos;
        while (peek().isSpace() && !newline(peek()))
            ++pos;
        k = K::Space;
    } else if (first && (c == '#' || c == QChar(0xff03))) {
        // #常量 is an ordinary expression. Only complete directive names at
        // the beginning of a line can introduce a preprocessing directive.
        ++pos;
        int i = pos;
        while (i < source.size() && source[i].isSpace() && !newline(source[i]))
            ++i;
        int start = i;
        while (int n = identifierLength(i))
            i += n;
        auto key = preprocessorKeywords().value(source.mid(start, i - start).toLower());
        if (key.isEmpty())
            k = K::Hash;
        else {
            pos = i;
            k = K::Preprocessor;
            t.spelling = "#" + key;
        }
    } else if (c == '\'' || c == QChar(0x2019) || c == QChar(0xff07)) {
        while (pos < source.size() && !newline(peek()))
            ++pos;
        k = K::Comment;
    } else if (c == '"' || c == QChar(0x201c)) {
        auto close = c == '"' ? QChar('"') : QChar(0x201d);
        ++pos;
        k = K::Invalid;
        while (pos < source.size() && !newline(peek())) {
            auto ch = source.at(pos++);
            if (ch == close) {
                k = K::Text;
                break;
            }
            if (c == '"' && ch == '\\' && pos < source.size() && !newline(peek()))
                ++pos;
        }
    } else if (c.isDigit() || (dot(c) && peek(1).isDigit())) {
        k = K::Number;
        ++pos;
        while (peek().isDigit())
            ++pos;
        if (dot(peek()) && !dot(c)) {
            ++pos;
            while (peek().isDigit())
                ++pos;
        }
        if (peek() == 'e' || peek() == 'E') {
            ++pos;
            if (sign(peek()))
                ++pos;
            while (peek().isDigit())
                ++pos;
        }
    } else if (first && dot(c) && identifierLength(pos + 1)) {
        k = K::Directive;
        ++pos;
        while (int n = identifierLength(pos))
            pos += n;
    } else if (identifierLength(pos)) {
        k = K::Identifier;
        while (int n = identifierLength(pos))
            pos += n;
    } else {
        // Dates and array subscripts share brackets. Only a numeric year
        // followed by 年 is a date here. a[1][i] stays four delimiters.
        if ((c == '[' || c == QChar(0xff3b)) && peek(1).isDigit()) {
            int i = 1;
            while (peek(i).isDigit())
                ++i;
            if (peek(i) == QChar(0x5e74)) {
                k = K::Invalid;
                pos += i + 1;
                while (pos < source.size() && !newline(peek())) {
                    auto end = source.at(pos++);
                    if (end == ']' || end == QChar(0xff3d)) {
                        k = K::Date;
                        break;
                    }
                }
            }
        }
        if (pos == t.offset) {
            static const QStringList pairs{
                "==", "!=", "<>", "＜＞", "<=", ">=", "＜＝", "＞＝", "&&", "||"};
            pos += (pairs.contains(source.mid(pos, 2)) || (c.isHighSurrogate() && peek(1).isLowSurrogate()))
                       ? 2
                       : 1;
            k = K::Other;
        }
    }
    t.length = pos - t.offset;
    t.raw = source.mid(t.offset, t.length);
    t.byteLength = t.raw.toUtf8().size();
    byte += t.byteLength;
    if (k == K::Preprocessor) {
        first = false;
        return t;
    }
    t.spelling = k == K::Hash ? Str("#") : t.raw;
    if (k == K::Other) {
        t.spelling = canonical(t.raw);
        k = punctuation(t.spelling);
    } else if (k == K::Identifier) {
        if (t.raw == "真" || t.raw == "假")
            k = K::Boolean;
        else if (t.raw == "且" || t.raw == "或" || t.raw == "并且" || t.raw == "或者") {
            t.spelling = canonical(t.raw);
            k = K::Operator;
        }
    } else if (k == K::Number) {
        for (int i = 0; i < t.spelling.size(); ++i) {
            auto ch = t.spelling.at(i);
            if (ch.unicode() >= 128 && ch.isDigit())
                t.spelling[i] = QChar('0' + ch.digitValue());
            else if (ch == QChar(0xff0e))
                t.spelling[i] = '.';
            else if (ch == QChar(0xff0b))
                t.spelling[i] = '+';
            else if (ch == QChar(0xff0d))
                t.spelling[i] = '-';
        }
    } else if (k == K::Directive && c != '.')
        t.spelling[0] = '.';
    if (!t.trivia())
        first = false;
    return t;
}
QVector<Token> Lexer::all() {
    QVector<Token> tokens;
    do {
        tokens.append(next());
    } while (tokens.last().kind != K::End);
    return tokens;
}
} // namespace e
