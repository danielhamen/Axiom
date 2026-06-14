#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace axiom {

struct SourceLocation {
    std::size_t offset = 0;
    std::size_t line = 1;
    std::size_t column = 1;
};

struct SourceRange {
    SourceLocation start{};
    SourceLocation end{};
    std::string file;
};

enum class TokenKind : std::uint16_t {
    EndOfFile,
    Invalid,
    Newline,

    Identifier,
    Integer,
    Float,
    String,
    Char,
    DocComment,

    KeywordUse,
    KeywordModule,
    KeywordTypealias,
    KeywordExport,
    KeywordNamespace,
    KeywordLet,
    KeywordImm,
    KeywordStatic,
    KeywordFn,
    KeywordRet,
    KeywordStruct,
    KeywordException,
    KeywordFor,
    KeywordIn,
    KeywordIf,
    KeywordElif,
    KeywordElse,
    KeywordDo,
    KeywordMatch,
    KeywordCase,
    KeywordDefault,
    KeywordGuard,
    KeywordWhile,
    KeywordBreak,
    KeywordContinue,
    KeywordTrue,
    KeywordFalse,
    KeywordNull,
    KeywordInterface,
    KeywordImplements,
    KeywordExtends,
    KeywordTry,
    KeywordCatch,
    KeywordFinally,
    KeywordThrow,
    KeywordPublic,
    KeywordPrivate,
    KeywordProtected,
    KeywordGoto,
    KeywordLabel,
    KeywordAnd,
    KeywordOr,
    KeywordNot,
    KeywordIs,
    KeywordAs,

    LeftParen,
    RightParen,
    LeftBrace,
    RightBrace,
    LeftBracket,
    RightBracket,
    LeftAngle,
    RightAngle,

    Comma,
    Colon,
    Semicolon,
    Dot,
    Range,
    InclusiveRange,
    DoubleColon,
    Arrow,
    FatArrow,
    Probabilistic,
    NullCoalesce,
    PipeForward,

    Plus,
    Minus,
    Star,
    Slash,
    Backslash,
    Percent,
    Bang,
    Question,
    At,
    Equal,
    PlusEqual,
    MinusEqual,
    StarEqual,
    SlashEqual,
    PercentEqual,
    AmpEqual,
    PipeEqual,
    CaretEqual,
    ShiftLeftEqual,
    ShiftRightEqual,
    EqualEqual,
    BangEqual,
    LessEqual,
    GreaterEqual,
    ShiftLeft,
    ShiftRight,
    AndAnd,
    OrOr,
    Amp,
    Pipe,
    Caret,
    Tilde,
};

struct Token {
    TokenKind kind = TokenKind::Invalid;
    std::string lexeme;
    SourceRange range{};
};

struct TokenizeDiagnostic {
    std::string message;
    SourceRange range{};
};

struct TokenizeResult {
    std::vector<Token> tokens;
    std::vector<TokenizeDiagnostic> diagnostics;
};

std::string_view token_kind_name(TokenKind kind);
TokenizeResult tokenize(std::string_view source);

} // namespace axiom
