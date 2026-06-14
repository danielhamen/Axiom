#include "tokenizer.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace axiom {

namespace {

constexpr char kInterpolationStart = '\x1E';
constexpr char kInterpolationEnd = '\x1F';

bool is_identifier_start(char ch) {
    return std::isalpha(static_cast<unsigned char>(ch)) || ch == '_';
}

bool is_identifier_part(char ch) {
    return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_';
}

bool is_xml_name_start(char ch) {
    return std::isalpha(static_cast<unsigned char>(ch)) || ch == '_' || ch == ':';
}

bool is_xml_name_part(char ch) {
    return is_xml_name_start(ch) || std::isdigit(static_cast<unsigned char>(ch)) ||
           ch == '-' || ch == '.';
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

    bool starts_with(std::string_view text) const {
        for (std::size_t i = 0; i < text.size(); i++) {
            if (peek(i) != text[i]) {
                return false;
            }
        }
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
                if (match('>')) {
                    add_simple(TokenKind::Probabilistic, start);
                } else {
                    add_simple(match('?') ? TokenKind::NullCoalesce : TokenKind::Question, start);
                }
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
                if (match('<')) {
                    add_simple(match('=') ? TokenKind::ShiftLeftEqual : TokenKind::ShiftLeft, start);
                } else {
                    add_simple(match('=') ? TokenKind::LessEqual : TokenKind::LeftAngle, start);
                }
                return;
            case '>':
                if (match('>')) {
                    add_simple(match('=') ? TokenKind::ShiftRightEqual : TokenKind::ShiftRight, start);
                } else {
                    add_simple(match('=') ? TokenKind::GreaterEqual : TokenKind::RightAngle, start);
                }
                return;
            case '&':
                if (match('&')) {
                    add_simple(TokenKind::AndAnd, start);
                } else {
                    add_simple(match('=') ? TokenKind::AmpEqual : TokenKind::Amp, start);
                }
                return;
            case '|':
                if (match('|')) {
                    add_simple(TokenKind::OrOr, start);
                } else {
                    if (match('>')) {
                        add_simple(TokenKind::PipeForward, start);
                    } else {
                        add_simple(match('=') ? TokenKind::PipeEqual : TokenKind::Pipe, start);
                    }
                }
                return;
            case '^':
                add_simple(match('=') ? TokenKind::CaretEqual : TokenKind::Caret, start);
                return;
            case '~':
                add_simple(TokenKind::Tilde, start);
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
            if (peek() == '(') {
                advance();
                value += kInterpolationStart;
                value += scan_interpolation(start);
                value += kInterpolationEnd;
                continue;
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

    std::string scan_interpolation(SourceLocation string_start) {
        std::string raw;
        std::size_t depth = 1;
        while (!is_at_end()) {
            const char ch = advance();
            if (ch == '"' || ch == '\'') {
                raw += ch;
                raw += scan_interpolation_quoted(ch, string_start);
                continue;
            }
            if (ch == '(') {
                depth++;
                raw += ch;
                continue;
            }
            if (ch == ')') {
                depth--;
                if (depth == 0) {
                    return raw;
                }
                raw += ch;
                continue;
            }
            raw += ch;
        }
        diagnostic("Unterminated string interpolation", string_start);
        return raw;
    }

    std::string scan_interpolation_quoted(char quote, SourceLocation string_start) {
        std::string raw;
        while (!is_at_end()) {
            const char ch = advance();
            raw += ch;
            if (ch == '\\') {
                if (!is_at_end()) {
                    raw += advance();
                }
                continue;
            }
            if (ch == quote) {
                return raw;
            }
            if (ch == '\n') {
                diagnostic("Unterminated string interpolation literal", string_start);
                return raw;
            }
        }
        diagnostic("Unterminated string interpolation literal", string_start);
        return raw;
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
        auto consume_digits = [&]() {
            while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') {
                advance();
            }
        };
        auto clean = [](std::string value) {
            value.erase(std::remove(value.begin(), value.end(), '_'), value.end());
            return value;
        };
        auto parse_prefixed_integer = [&](int base, std::size_t prefix_len) {
            consume_digits();
            std::string raw(source_.substr(start.offset + prefix_len, location_.offset - start.offset - prefix_len));
            raw = clean(std::move(raw));
            std::uint64_t value = 0;
            for (char ch : raw) {
                int digit = -1;
                if (ch >= '0' && ch <= '9') digit = ch - '0';
                else if (ch >= 'a' && ch <= 'f') digit = 10 + ch - 'a';
                else if (ch >= 'A' && ch <= 'F') digit = 10 + ch - 'A';
                if (digit < 0 || digit >= base) {
                    diagnostic("Invalid digit in numeric literal", start);
                    add(TokenKind::Invalid, start, location_, std::string(source_.substr(start.offset, location_.offset - start.offset)));
                    return;
                }
                if (value > (std::numeric_limits<std::uint64_t>::max() - static_cast<std::uint64_t>(digit)) / static_cast<std::uint64_t>(base)) {
                    diagnostic("Integer literal is too large", start);
                    add(TokenKind::Invalid, start, location_, std::string(source_.substr(start.offset, location_.offset - start.offset)));
                    return;
                }
                value = value * static_cast<std::uint64_t>(base) + static_cast<std::uint64_t>(digit);
            }
            add(TokenKind::Integer, start, location_, std::to_string(value));
        };

        if (source_[start.offset] == '0' && (peek() == 'x' || peek() == 'X')) {
            advance();
            parse_prefixed_integer(16, 2);
            return;
        }
        if (source_[start.offset] == '0' && (peek() == 'b' || peek() == 'B')) {
            advance();
            parse_prefixed_integer(2, 2);
            return;
        }
        if (source_[start.offset] == '0' && (peek() == 'o' || peek() == 'O')) {
            advance();
            parse_prefixed_integer(8, 2);
            return;
        }

        auto consume_decimal_tail = [&]() {
            while (true) {
                if (std::isdigit(static_cast<unsigned char>(peek()))) {
                    advance();
                    continue;
                }
                if (peek() == '_' && std::isdigit(static_cast<unsigned char>(peek(1)))) {
                    advance();
                    advance();
                    continue;
                }
                break;
            }
        };

        consume_decimal_tail();

        TokenKind kind = TokenKind::Integer;
        if (peek() == '.' && peek(1) != '.' && std::isdigit(static_cast<unsigned char>(peek(1)))) {
            kind = TokenKind::Float;
            advance();
            consume_decimal_tail();
        }

        add(kind, start, location_, clean(std::string(source_.substr(start.offset, location_.offset - start.offset))));
    }

    void scan_raw_document_literal(SourceLocation start) {
        std::string value;
        while (!is_at_end() && peek() != '\n' && peek() != ';') {
            value += advance();
        }
        add(TokenKind::String, start, location_, std::move(value));
    }

    void consume_raw_xml_until(std::string& value, std::string_view terminator) {
        while (!is_at_end()) {
            value += advance();
            if (value.size() >= terminator.size() &&
                value.compare(value.size() - terminator.size(),
                              terminator.size(),
                              terminator.data(),
                              terminator.size()) == 0) {
                return;
            }
        }
    }

    void consume_xml_tag_tail(std::string& tag_text, bool& self_closing) {
        char quote = '\0';
        char last_non_space = '\0';
        while (!is_at_end()) {
            const char ch = advance();
            tag_text += ch;
            if (quote != '\0') {
                if (ch == quote) {
                    quote = '\0';
                }
                continue;
            }
            if (ch == '"' || ch == '\'') {
                quote = ch;
                continue;
            }
            if (ch == '>') {
                self_closing = last_non_space == '/';
                return;
            }
            if (!std::isspace(static_cast<unsigned char>(ch))) {
                last_non_space = ch;
            }
        }
    }

    void scan_xml_document_literal(SourceLocation start, bool parenthesized) {
        std::string value;
        std::vector<std::string> stack;
        bool saw_root = false;
        bool terminated = false;
        SourceLocation token_end = start;

        while (!is_at_end()) {
            if (peek() != '<') {
                value += advance();
                continue;
            }

            if (starts_with("<!--")) {
                consume_raw_xml_until(value, "-->");
                continue;
            }
            if (starts_with("<![CDATA[")) {
                consume_raw_xml_until(value, "]]>");
                continue;
            }
            if (starts_with("<?")) {
                consume_raw_xml_until(value, "?>");
                continue;
            }
            if (starts_with("<!")) {
                consume_raw_xml_until(value, ">");
                continue;
            }

            std::string tag_text;
            tag_text += advance();
            const bool closing = match('/');
            if (closing) {
                tag_text += '/';
            }

            while (std::isspace(static_cast<unsigned char>(peek()))) {
                tag_text += advance();
            }

            std::string name;
            if (!is_xml_name_start(peek())) {
                while (!is_at_end()) {
                    const char ch = advance();
                    tag_text += ch;
                    if (ch == '>') {
                        break;
                    }
                }
                value += tag_text;
                continue;
            }
            while (is_xml_name_part(peek())) {
                const char ch = advance();
                name += ch;
                tag_text += ch;
            }

            bool self_closing = false;
            consume_xml_tag_tail(tag_text, self_closing);
            value += tag_text;

            if (closing) {
                if (stack.empty()) {
                    diagnostic("Unexpected XML closing tag: " + name, start);
                } else if (stack.back() != name) {
                    diagnostic("Mismatched XML closing tag: expected </" + stack.back() +
                                   ">, found </" + name + ">",
                               start);
                    auto found = std::find(stack.rbegin(), stack.rend(), name);
                    if (found != stack.rend()) {
                        stack.erase(found.base() - 1, stack.end());
                    }
                } else {
                    stack.pop_back();
                }
                if (saw_root && stack.empty()) {
                    terminated = true;
                    token_end = location_;
                    break;
                }
                continue;
            }

            saw_root = true;
            if (!self_closing) {
                stack.push_back(std::move(name));
            } else if (stack.empty()) {
                terminated = true;
                token_end = location_;
                break;
            }
        }

        if (!terminated) {
            diagnostic(stack.empty() ? "Unterminated XML literal" :
                                       "Unterminated XML literal; expected closing </" + stack.back() + ">",
                       start);
            token_end = location_;
        }

        if (parenthesized) {
            while (std::isspace(static_cast<unsigned char>(peek()))) {
                advance();
            }
            if (!match(')')) {
                diagnostic("Expected ')' after parenthesized XML literal", start);
            }
        }

        add(TokenKind::String, start, token_end, std::move(value));
    }

    void scan_identifier(SourceLocation start) {
        while (is_identifier_part(peek())) {
            advance();
        }

        std::string text(source_.substr(start.offset, location_.offset - start.offset));
        const std::string keyword_text = text;
        add(keyword_kind(keyword_text), start, location_, std::move(text));

        if (keyword_text != "xml" && keyword_text != "yaml" && keyword_text != "csv") {
            return;
        }

        std::size_t distance = 0;
        while (peek(distance) == ' ' || peek(distance) == '\t' || peek(distance) == '\r') {
            distance++;
        }
        const char next = peek(distance);
        bool parenthesized_xml = false;
        if (keyword_text == "xml" && next == '(') {
            std::size_t inner = distance + 1;
            while (std::isspace(static_cast<unsigned char>(peek(inner)))) {
                inner++;
            }
            parenthesized_xml = peek(inner) == '<';
        }
        const bool starts_raw_xml = keyword_text == "xml" && (next == '<' || parenthesized_xml);
        const bool starts_raw_data =
            (keyword_text == "yaml" || keyword_text == "csv") &&
            next != '\0' && next != '\n' && next != ';' && next != '"' &&
            next != '{' && next != '[' && next != '(' && next != '.';
        if (!starts_raw_xml && !starts_raw_data) {
            return;
        }

        while (peek() == ' ' || peek() == '\t' || peek() == '\r') {
            advance();
        }
        if (starts_raw_xml) {
            if (parenthesized_xml) {
                advance();
                while (std::isspace(static_cast<unsigned char>(peek()))) {
                    advance();
                }
            }
            scan_xml_document_literal(location_, parenthesized_xml);
            return;
        }
        scan_raw_document_literal(location_);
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
            {"and", TokenKind::KeywordAnd},
            {"or", TokenKind::KeywordOr},
            {"not", TokenKind::KeywordNot},
            {"is", TokenKind::KeywordIs},
            {"as", TokenKind::KeywordAs},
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
        case TokenKind::KeywordAnd: return "and";
        case TokenKind::KeywordOr: return "or";
        case TokenKind::KeywordNot: return "not";
        case TokenKind::KeywordIs: return "is";
        case TokenKind::KeywordAs: return "as";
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
        case TokenKind::Probabilistic: return "?>";
        case TokenKind::NullCoalesce: return "??";
        case TokenKind::PipeForward: return "|>";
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
        case TokenKind::AmpEqual: return "&=";
        case TokenKind::PipeEqual: return "|=";
        case TokenKind::CaretEqual: return "^=";
        case TokenKind::ShiftLeftEqual: return "<<=";
        case TokenKind::ShiftRightEqual: return ">>=";
        case TokenKind::EqualEqual: return "==";
        case TokenKind::BangEqual: return "!=";
        case TokenKind::LessEqual: return "<=";
        case TokenKind::GreaterEqual: return ">=";
        case TokenKind::ShiftLeft: return "<<";
        case TokenKind::ShiftRight: return ">>";
        case TokenKind::AndAnd: return "&&";
        case TokenKind::OrOr: return "||";
        case TokenKind::Amp: return "&";
        case TokenKind::Pipe: return "|";
        case TokenKind::Caret: return "^";
        case TokenKind::Tilde: return "~";
    }
    return "Unknown";
}

TokenizeResult tokenize(std::string_view source) {
    return Tokenizer(source).run();
}

} // namespace axiom
