#pragma once
#include "project.hpp"

namespace e {
// Offsets into a QString and editor columns count UTF-16 code units. Byte
// ranges address the original UTF-8 file. Offsets start at 0, lines/columns at 1.
enum class TokenKind {
    End,
    Invalid,
    Space,
    Newline,
    Comment,
    Directive,
    Identifier,
    Number,
    Text,
    Boolean,
    Date,
    Operator,
    LeftParen,
    RightParen,
    LeftBracket,
    RightBracket,
    LeftBrace,
    RightBrace,
    Comma,
    Dot,
    Hash,
    Ampersand,
    Other,
    Preprocessor
};

struct Token {
    TokenKind kind = TokenKind::End;
    int offset = 0, length = 0, line = 1, column = 1;
    int byteOffset = 0, byteLength = 0;
    Str raw;      // verbatim, including quotes, whitespace and line endings
    Str spelling; // canonical punctuation, unmodified identifiers
    bool trivia() const {
        return kind == TokenKind::Space || kind == TokenKind::Newline || kind == TokenKind::Comment;
    }
    static Str kindName(TokenKind kind);
};

const QMap<Str, Str> &preprocessorKeywords();
class Lexer {
    Str source;
    int pos = 0, row = 1, begin = 0, byte = 0;
    bool first = true;
    QChar peek(int delta = 0) const;
    int identifierLength(int offset) const;

public:
    explicit Lexer(Str text, int line = 1) : source(std::move(text)), row(line) {}
    Token next();
    QVector<Token> all();
};
} // namespace e
