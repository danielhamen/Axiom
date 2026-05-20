#include "tokenizer.hpp"

#include <cctype>
#include <string_view>
#include <unordered_map>

namespace axiom {

namespace {

bool is_identifier_start(char ch) {
    return std::isalpha(static_cast<unsigned char>(ch)) || ch == '_';
}

bool is_identifier_part(char ch) {
    return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_';
}

class Tokenizer {
public:
    explicit Tokenizer(std::string_view source) : source_(source) {}

    TokenizeResult run() {
        while (!is_at_end()) {
            scan_token();
        }

        Token eof;
        eof.kind = TokenKind::EndOfFile;
        eof.range.start = location_;
        eof.range.end = location_;
        result_.tokens.push_back(std::move(eof));
        return std::move(result_);
    }

private:
    bool is_at_end() const {
        return offset_ >= source_.size();
    }

    char peek(std::size_t distance = 0) const {
        const std::size_t index = offset_ + distance;
        return index < source_.size() ? source_[index] : '\0';
    }

    char advance() {
        const char ch = source_[offset_++];
        if (ch == '\n') {
            location_.line++;
            location_.column = 1;
        } else {
            location_.column++;
        }
        location_.offset = offset_;
        return ch;
    }

    bool match(char expected) {
        if (peek() != expected) {
            return false;
        }
        advance();
        return true;
    }

    void add(TokenKind kind, SourceLocation start, SourceLocation end, std::string lexeme) {
        Token token;
        token.kind = kind;
        token.lexeme = std::move(lexeme);
        token.range.start = start;
        token.range.end = end;
        result_.tokens.push_back(std::move(token));
    }

    void add_simple(TokenKind kind, SourceLocation start) {
        add(kind, start, location_, std::string(source_.substr(start.offset, location_.offset - start.offset)));
    }

    void diagnostic(std::string message, SourceLocation start) {
        TokenizeDiagnostic diag;
        diag.message = std::move(message);
        diag.range.start = start;
        diag.range.end = location_;
        result_.diagnostics.push_back(std::move(diag));
    }

    void scan_token() {
        const SourceLocation start = location_;
        const char ch = advance();

        switch (ch) {
            case ' ':
            case '\r':
            case '\t':
                return;
            case '\n':
                add(TokenKind::Newline, start, location_, "\n");
                return;
            case '(':
                add_simple(TokenKind::LeftParen, start);
                return;
            case ')':
                add_simple(TokenKind::RightParen, start);
                return;
            case '{':
                add_simple(TokenKind::LeftBrace, start);
                return;
            case '}':
                add_simple(TokenKind::RightBrace, start);
                return;
            case '[':
                add_simple(TokenKind::LeftBracket, start);
                return;
            case ']':
                add_simple(TokenKind::RightBracket, start);
                return;
            case ',':
                add_simple(TokenKind::Comma, start);
                return;
            case ':':
                add_simple(match(':') ? TokenKind::DoubleColon : TokenKind::Colon, start);
                return;
            case ';':
                add_simple(TokenKind::Semicolon, start);
                return;
            case '?':
                add_simple(TokenKind::Question, start);
                return;
            case '@':
                add_simple(TokenKind::At, start);
                return;
            case '.':
                if (match('.')) {
                    add_simple(match('.') ? TokenKind::InclusiveRange : TokenKind::Range, start);
                } else {
                    add_simple(TokenKind::Dot, start);
                }
                return;
            case '+':
                add_simple(match('=') ? TokenKind::PlusEqual : TokenKind::Plus, start);
                return;
            case '-':
                if (match('>')) {
                    add_simple(TokenKind::Arrow, start);
                } else {
                    add_simple(match('=') ? TokenKind::MinusEqual : TokenKind::Minus, start);
                }
                return;
            case '*':
                add_simple(match('=') ? TokenKind::StarEqual : TokenKind::Star, start);
                return;
            case '%':
                add_simple(match('=') ? TokenKind::PercentEqual : TokenKind::Percent, start);
                return;
            case '!':
                add_simple(match('=') ? TokenKind::BangEqual : TokenKind::Bang, start);
                return;
            case '=':
                if (match('>')) {
                    add_simple(TokenKind::FatArrow, start);
                } else {
                    add_simple(match('=') ? TokenKind::EqualEqual : TokenKind::Equal, start);
                }
                return;
            case '<':
                add_simple(match('=') ? TokenKind::LessEqual : TokenKind::LeftAngle, start);
                return;
            case '>':
                add_simple(match('=') ? TokenKind::GreaterEqual : TokenKind::RightAngle, start);
                return;
            case '&':
                add_simple(match('&') ? TokenKind::AndAnd : TokenKind::Amp, start);
                return;
            case '|':
                add_simple(match('|') ? TokenKind::OrOr : TokenKind::Pipe, start);
                return;
            case '^':
                add_simple(TokenKind::Caret, start);
                return;
            case '/':
                if (match('/')) {
                    while (!is_at_end() && peek() != '\n') {
                        advance();
                    }
                    return;
                }
                if (match('*')) {
                    scan_block_comment(start, peek() == '*');
                    return;
                }
                add_simple(match('=') ? TokenKind::SlashEqual : TokenKind::Slash, start);
                return;
            case '\\':
                add_simple(TokenKind::Backslash, start);
                return;
            case '"':
                scan_string(start);
                return;
            case '\'':
                scan_char(start);
                return;
            default:
                break;
        }

        if (std::isdigit(static_cast<unsigned char>(ch))) {
            scan_number(start);
            return;
        }
        if (is_identifier_start(ch)) {
            scan_identifier(start);
            return;
        }

        diagnostic("Unexpected character: " + std::string(1, ch), start);
        add(TokenKind::Invalid, start, location_, std::string(1, ch));
    }

    void scan_block_comment(SourceLocation start, bool is_doc_comment) {
        while (!is_at_end()) {
            if (peek() == '*' && peek(1) == '/') {
                advance();
                advance();
                if (is_doc_comment) {
                    add(TokenKind::DocComment,
                        start,
                        location_,
                        std::string(source_.substr(start.offset, location_.offset - start.offset)));
                }
                return;
            }
            advance();
        }
        diagnostic("Unterminated block comment", start);
    }

    void scan_string(SourceLocation start) {
        std::string value;
        while (!is_at_end() && peek() != '"') {
            const char ch = advance();
            if (ch == '\n') {
                diagnostic("Unterminated string literal", start);
                add(TokenKind::Invalid, start, location_, value);
                return;
            }
            if (ch != '\\') {
                value += ch;
                continue;
            }
            if (is_at_end()) {
                break;
            }
            const char escaped = advance();
            switch (escaped) {
                case 'n':
                    value += '\n';
                    break;
                case 'r':
                    value += '\r';
                    break;
                case 't':
                    value += '\t';
                    break;
                case '"':
                    value += '"';
                    break;
                case '\\':
                    value += '\\';
                    break;
                default:
                    value += escaped;
                    break;
            }
        }

        if (is_at_end()) {
            diagnostic("Unterminated string literal", start);
            add(TokenKind::Invalid, start, location_, value);
            return;
        }

        advance();
        add(TokenKind::String, start, location_, std::move(value));
    }

    void scan_char(SourceLocation start) {
        std::string value;
        if (is_at_end() || peek() == '\n') {
            diagnostic("Unterminated char literal", start);
            add(TokenKind::Invalid, start, location_, value);
            return;
        }

        char ch = advance();
        if (ch == '\\') {
            if (is_at_end()) {
                diagnostic("Unterminated char literal", start);
                add(TokenKind::Invalid, start, location_, value);
                return;
            }
            const char escaped = advance();
            switch (escaped) {
                case 'n': value += '\n'; break;
                case 'r': value += '\r'; break;
                case 't': value += '\t'; break;
                case '\'': value += '\''; break;
                case '\\': value += '\\'; break;
                default: value += escaped; break;
            }
        } else {
            value += ch;
        }

        if (is_at_end() || peek() != '\'') {
            diagnostic("Char literal must contain exactly one character", start);
            add(TokenKind::Invalid, start, location_, value);
            return;
        }
        advance();
        add(TokenKind::Char, start, location_, std::move(value));
    }

    void scan_number(SourceLocation start) {
        while (std::isdigit(static_cast<unsigned char>(peek()))) {
            advance();
        }

        TokenKind kind = TokenKind::Integer;
        if (peek() == '.' && peek(1) != '.' && std::isdigit(static_cast<unsigned char>(peek(1)))) {
            kind = TokenKind::Float;
            advance();
            while (std::isdigit(static_cast<unsigned char>(peek()))) {
                advance();
            }
        }

        add(kind, start, location_, std::string(source_.substr(start.offset, location_.offset - start.offset)));
    }

    void scan_identifier(SourceLocation start) {
        while (is_identifier_part(peek())) {
            advance();
        }

        std::string text(source_.substr(start.offset, location_.offset - start.offset));
        add(keyword_kind(text), start, location_, std::move(text));
    }

    static TokenKind keyword_kind(const std::string& text) {
        static const std::unordered_map<std::string, TokenKind> keywords = {
            {"use", TokenKind::KeywordUse},
            {"module", TokenKind::KeywordModule},
            {"typealias", TokenKind::KeywordTypealias},
            {"export", TokenKind::KeywordExport},
            {"namespace", TokenKind::KeywordNamespace},
            {"let", TokenKind::KeywordLet},
            {"imm", TokenKind::KeywordImm},
            {"static", TokenKind::KeywordStatic},
            {"fn", TokenKind::KeywordFn},
            {"ret", TokenKind::KeywordRet},
            {"struct", TokenKind::KeywordStruct},
            {"exception", TokenKind::KeywordException},
            {"for", TokenKind::KeywordFor},
            {"in", TokenKind::KeywordIn},
            {"if", TokenKind::KeywordIf},
            {"elif", TokenKind::KeywordElif},
            {"else", TokenKind::KeywordElse},
            {"do", TokenKind::KeywordDo},
            {"match", TokenKind::KeywordMatch},
            {"case", TokenKind::KeywordCase},
            {"default", TokenKind::KeywordDefault},
            {"guard", TokenKind::KeywordGuard},
            {"while", TokenKind::KeywordWhile},
            {"break", TokenKind::KeywordBreak},
            {"continue", TokenKind::KeywordContinue},
            {"true", TokenKind::KeywordTrue},
            {"false", TokenKind::KeywordFalse},
            {"null", TokenKind::KeywordNull},
            {"interface", TokenKind::KeywordInterface},
            {"implements", TokenKind::KeywordImplements},
            {"extends", TokenKind::KeywordExtends},
            {"try", TokenKind::KeywordTry},
            {"catch", TokenKind::KeywordCatch},
            {"finally", TokenKind::KeywordFinally},
            {"throw", TokenKind::KeywordThrow},
            {"public", TokenKind::KeywordPublic},
            {"private", TokenKind::KeywordPrivate},
            {"protected", TokenKind::KeywordProtected},
            {"goto", TokenKind::KeywordGoto},
            {"label", TokenKind::KeywordLabel},
        };
        const auto it = keywords.find(text);
        return it == keywords.end() ? TokenKind::Identifier : it->second;
    }

    std::string_view source_;
    std::size_t offset_ = 0;
    SourceLocation location_{};
    TokenizeResult result_;
};

} // namespace

std::string_view token_kind_name(TokenKind kind) {
    switch (kind) {
        case TokenKind::EndOfFile: return "EndOfFile";
        case TokenKind::Invalid: return "Invalid";
        case TokenKind::Newline: return "Newline";
        case TokenKind::Identifier: return "Identifier";
        case TokenKind::Integer: return "Integer";
        case TokenKind::Float: return "Float";
        case TokenKind::String: return "String";
        case TokenKind::Char: return "Char";
        case TokenKind::DocComment: return "DocComment";
        case TokenKind::KeywordUse: return "use";
        case TokenKind::KeywordModule: return "module";
        case TokenKind::KeywordTypealias: return "typealias";
        case TokenKind::KeywordExport: return "export";
        case TokenKind::KeywordNamespace: return "namespace";
        case TokenKind::KeywordLet: return "let";
        case TokenKind::KeywordImm: return "imm";
        case TokenKind::KeywordStatic: return "static";
        case TokenKind::KeywordFn: return "fn";
        case TokenKind::KeywordRet: return "ret";
        case TokenKind::KeywordStruct: return "struct";
        case TokenKind::KeywordException: return "exception";
        case TokenKind::KeywordFor: return "for";
        case TokenKind::KeywordIn: return "in";
        case TokenKind::KeywordIf: return "if";
        case TokenKind::KeywordElif: return "elif";
        case TokenKind::KeywordElse: return "else";
        case TokenKind::KeywordDo: return "do";
        case TokenKind::KeywordMatch: return "match";
        case TokenKind::KeywordCase: return "case";
        case TokenKind::KeywordDefault: return "default";
        case TokenKind::KeywordGuard: return "guard";
        case TokenKind::KeywordWhile: return "while";
        case TokenKind::KeywordBreak: return "break";
        case TokenKind::KeywordContinue: return "continue";
        case TokenKind::KeywordTrue: return "true";
        case TokenKind::KeywordFalse: return "false";
        case TokenKind::KeywordNull: return "null";
        case TokenKind::KeywordInterface: return "interface";
        case TokenKind::KeywordImplements: return "implements";
        case TokenKind::KeywordExtends: return "extends";
        case TokenKind::KeywordTry: return "try";
        case TokenKind::KeywordCatch: return "catch";
        case TokenKind::KeywordFinally: return "finally";
        case TokenKind::KeywordThrow: return "throw";
        case TokenKind::KeywordPublic: return "public";
        case TokenKind::KeywordPrivate: return "private";
        case TokenKind::KeywordProtected: return "protected";
        case TokenKind::KeywordGoto: return "goto";
        case TokenKind::KeywordLabel: return "label";
        case TokenKind::LeftParen: return "(";
        case TokenKind::RightParen: return ")";
        case TokenKind::LeftBrace: return "{";
        case TokenKind::RightBrace: return "}";
        case TokenKind::LeftBracket: return "[";
        case TokenKind::RightBracket: return "]";
        case TokenKind::LeftAngle: return "<";
        case TokenKind::RightAngle: return ">";
        case TokenKind::Comma: return ",";
        case TokenKind::Colon: return ":";
        case TokenKind::Semicolon: return ";";
        case TokenKind::Dot: return ".";
        case TokenKind::Range: return "..";
        case TokenKind::InclusiveRange: return "...";
        case TokenKind::DoubleColon: return "::";
        case TokenKind::Arrow: return "->";
        case TokenKind::FatArrow: return "=>";
        case TokenKind::Plus: return "+";
        case TokenKind::Minus: return "-";
        case TokenKind::Star: return "*";
        case TokenKind::Slash: return "/";
        case TokenKind::Backslash: return "\\";
        case TokenKind::Percent: return "%";
        case TokenKind::Bang: return "!";
        case TokenKind::Question: return "?";
        case TokenKind::At: return "@";
        case TokenKind::Equal: return "=";
        case TokenKind::PlusEqual: return "+=";
        case TokenKind::MinusEqual: return "-=";
        case TokenKind::StarEqual: return "*=";
        case TokenKind::SlashEqual: return "/=";
        case TokenKind::PercentEqual: return "%=";
        case TokenKind::EqualEqual: return "==";
        case TokenKind::BangEqual: return "!=";
        case TokenKind::LessEqual: return "<=";
        case TokenKind::GreaterEqual: return ">=";
        case TokenKind::AndAnd: return "&&";
        case TokenKind::OrOr: return "||";
        case TokenKind::Amp: return "&";
        case TokenKind::Pipe: return "|";
        case TokenKind::Caret: return "^";
    }
    return "Unknown";
}

TokenizeResult tokenize(std::string_view source) {
    return Tokenizer(source).run();
}

} // namespace axiom
