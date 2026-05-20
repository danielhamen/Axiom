#include "parse.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <utility>

namespace axiom {

namespace {

enum class Precedence : int {
    None = 0,
    Assignment = 1,
    LogicalOr = 2,
    LogicalAnd = 3,
    Equality = 4,
    Comparison = 5,
    Range = 6,
    Term = 7,
    Factor = 8,
    Prefix = 9,
    Postfix = 10,
};

int precedence(TokenKind kind) {
    switch (kind) {
        case TokenKind::Equal:
        case TokenKind::PlusEqual:
        case TokenKind::MinusEqual:
        case TokenKind::StarEqual:
        case TokenKind::SlashEqual:
        case TokenKind::PercentEqual:
            return static_cast<int>(Precedence::Assignment);
        case TokenKind::OrOr:
            return static_cast<int>(Precedence::LogicalOr);
        case TokenKind::AndAnd:
            return static_cast<int>(Precedence::LogicalAnd);
        case TokenKind::EqualEqual:
        case TokenKind::BangEqual:
            return static_cast<int>(Precedence::Equality);
        case TokenKind::LeftAngle:
        case TokenKind::RightAngle:
        case TokenKind::LessEqual:
        case TokenKind::GreaterEqual:
            return static_cast<int>(Precedence::Comparison);
        case TokenKind::Range:
        case TokenKind::InclusiveRange:
            return static_cast<int>(Precedence::Range);
        case TokenKind::Plus:
        case TokenKind::Minus:
            return static_cast<int>(Precedence::Term);
        case TokenKind::Star:
        case TokenKind::Slash:
        case TokenKind::Percent:
            return static_cast<int>(Precedence::Factor);
        default:
            return static_cast<int>(Precedence::None);
    }
}

bool is_assignment(TokenKind kind) {
    return kind == TokenKind::Equal ||
           kind == TokenKind::PlusEqual ||
           kind == TokenKind::MinusEqual ||
           kind == TokenKind::StarEqual ||
           kind == TokenKind::SlashEqual ||
           kind == TokenKind::PercentEqual;
}

bool is_statement_boundary(TokenKind kind) {
    return kind == TokenKind::Newline ||
           kind == TokenKind::Semicolon ||
           kind == TokenKind::RightBrace ||
           kind == TokenKind::EndOfFile;
}

bool starts_implicit_call_argument(TokenKind kind) {
    return kind == TokenKind::Identifier ||
           kind == TokenKind::Integer ||
           kind == TokenKind::Float ||
           kind == TokenKind::String ||
           kind == TokenKind::Char ||
           kind == TokenKind::KeywordTrue ||
           kind == TokenKind::KeywordFalse ||
           kind == TokenKind::KeywordNull ||
           kind == TokenKind::LeftParen ||
           kind == TokenKind::LeftBracket ||
           kind == TokenKind::LeftBrace;
}

SourceRange join(SourceRange start, SourceRange end) {
    SourceRange range;
    range.start = start.start;
    range.end = end.end;
    return range;
}

std::string to_lower_ascii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::string trim_ascii(const std::string& value) {
    std::size_t start = 0;
    while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start]))) {
        start++;
    }
    std::size_t end = value.size();
    while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
        end--;
    }
    return value.substr(start, end - start);
}

std::string first_word(std::string& value) {
    value = trim_ascii(value);
    std::size_t end = 0;
    while (end < value.size() && !std::isspace(static_cast<unsigned char>(value[end]))) {
        end++;
    }
    std::string word = value.substr(0, end);
    value = trim_ascii(value.substr(end));
    return word;
}

std::string normalize_doc_comment_text(const std::string& raw) {
    std::string body = raw;
    if (body.rfind("/**", 0) == 0) {
        body = body.substr(3);
    }
    if (body.size() >= 2 && body.substr(body.size() - 2) == "*/") {
        body.resize(body.size() - 2);
    }

    std::istringstream stream(body);
    std::string line;
    std::vector<std::string> lines;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        std::size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) {
            i++;
        }
        if (i < line.size() && line[i] == '*') {
            i++;
            if (i < line.size() && line[i] == ' ') {
                i++;
            }
        }
        lines.push_back(line.substr(i));
    }
    while (!lines.empty() && trim_ascii(lines.front()).empty()) {
        lines.erase(lines.begin());
    }
    while (!lines.empty() && trim_ascii(lines.back()).empty()) {
        lines.pop_back();
    }
    std::ostringstream out;
    for (std::size_t i = 0; i < lines.size(); i++) {
        if (i > 0) {
            out << "\n";
        }
        out << lines[i];
    }
    return out.str();
}

class Parser {
public:
    explicit Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {
        if (tokens_.empty()) {
            Token eof;
            eof.kind = TokenKind::EndOfFile;
            tokens_.push_back(std::move(eof));
        }
    }

    ParseResult run() {
        result_.ast.range.start = current().range.start;
        skip_boundaries();
        while (!check(TokenKind::EndOfFile)) {
            auto declaration = parse_declaration();
            if (declaration) {
                result_.ast.declarations.push_back(std::move(declaration));
            } else {
                synchronize();
            }
            skip_boundaries();
        }
        result_.ast.range.end = current().range.end;
        return std::move(result_);
    }

private:
    const Token& current() const {
        return tokens_[index_];
    }

    const Token& previous() const {
        return tokens_[index_ == 0 ? 0 : index_ - 1];
    }

    const Token& peek(std::size_t distance) const {
        const std::size_t target = index_ + distance;
        return tokens_[target < tokens_.size() ? target : tokens_.size() - 1];
    }

    bool check(TokenKind kind) const {
        return current().kind == kind;
    }

    bool is_at_end() const {
        return check(TokenKind::EndOfFile);
    }

    const Token& advance() {
        if (!is_at_end()) {
            index_++;
        }
        return previous();
    }

    bool match(TokenKind kind) {
        if (!check(kind)) {
            return false;
        }
        advance();
        return true;
    }

    Token consume(TokenKind kind, const std::string& message) {
        if (check(kind)) {
            return advance();
        }
        Token token = current();
        std::ostringstream rendered;
        rendered << message << " (found `" << token.lexeme << "` as " << token_kind_name(token.kind) << ")";
        error(current(), rendered.str());
        if (!is_at_end() && !is_statement_boundary(current().kind)) {
            advance();
        }
        return token;
    }

    void error(const Token& token, std::string message) {
        ParseDiagnostic diag;
        diag.message = std::move(message);
        diag.range = token.range;
        result_.parse_diagnostics.push_back(std::move(diag));
    }

    void skip_boundaries() {
        while (match(TokenKind::Newline) || match(TokenKind::Semicolon)) {
        }
    }

    void finish_statement() {
        if (match(TokenKind::Semicolon)) {
            while (match(TokenKind::Newline)) {
            }
            return;
        }
        if (match(TokenKind::Newline)) {
            skip_boundaries();
            return;
        }
        if (!check(TokenKind::RightBrace) && !check(TokenKind::EndOfFile)) {
            error(current(), "Expected statement terminator");
        }
    }

    void synchronize() {
        while (!is_at_end()) {
            if (is_statement_boundary(current().kind)) {
                skip_boundaries();
                return;
            }
            switch (current().kind) {
                case TokenKind::KeywordUse:
                case TokenKind::KeywordModule:
                case TokenKind::KeywordTypealias:
                case TokenKind::KeywordExport:
                case TokenKind::KeywordNamespace:
                case TokenKind::KeywordLet:
                case TokenKind::KeywordImm:
                case TokenKind::KeywordStatic:
                case TokenKind::KeywordFn:
                case TokenKind::KeywordStruct:
                case TokenKind::KeywordException:
                case TokenKind::KeywordInterface:
                case TokenKind::KeywordFor:
                case TokenKind::KeywordRet:
                case TokenKind::KeywordTry:
                case TokenKind::KeywordThrow:
                case TokenKind::KeywordDo:
                case TokenKind::KeywordMatch:
                case TokenKind::KeywordCase:
                case TokenKind::KeywordDefault:
                case TokenKind::KeywordGuard:
                case TokenKind::KeywordWhile:
                case TokenKind::KeywordIf:
                case TokenKind::KeywordElif:
                    return;
                default:
                    advance();
                    break;
            }
        }
    }

    std::unique_ptr<Statement> parse_declaration() {
        skip_boundaries();
        Documentation documentation = parse_documentation_comments();
        if (check(TokenKind::Identifier)) {
            const std::string lowered = to_lower_ascii(current().lexeme);
            if (lowered == "include" || lowered == "import") {
                error(current(), "Use `use <Module>` for imports; `" + current().lexeme + "` is not a valid import keyword");
                advance();
                while (!is_at_end() && !is_statement_boundary(current().kind)) {
                    advance();
                }
                finish_statement();
                return nullptr;
            }
            if (lowered == "func") {
                error(current(), "Use `fn` to declare functions (e.g. `fn name(...) { ... }`)");
            } else if (lowered == "const") {
                error(current(), "Use `imm` for immutable bindings or `let` for mutable bindings");
            } else if (lowered == "var") {
                error(current(), "Use `let` for variable bindings");
            }
        }
        std::vector<Decorator> decorators = parse_decorators();
        if (match(TokenKind::KeywordExport)) {
            reject_decorators_on_non_declaration(decorators, "export declarations");
            return parse_export_declaration(previous());
        }
        if (match(TokenKind::KeywordUse)) {
            reject_decorators_on_non_declaration(decorators, "use declarations");
            return parse_use_declaration(previous());
        }
        if (match(TokenKind::KeywordModule)) {
            auto node = parse_module_declaration(previous());
            attach_decorators(*node, std::move(decorators));
            attach_documentation(*node, std::move(documentation));
            return node;
        }
        if (match(TokenKind::KeywordTypealias)) {
            auto node = parse_type_alias_declaration(previous());
            attach_decorators(*node, std::move(decorators));
            attach_documentation(*node, std::move(documentation));
            return node;
        }
        if (match(TokenKind::KeywordNamespace)) {
            auto node = parse_namespace_declaration(previous());
            attach_decorators(*node, std::move(decorators));
            attach_documentation(*node, std::move(documentation));
            return node;
        }
        if (match(TokenKind::KeywordLet)) {
            auto node = parse_variable_declaration(previous(), false);
            attach_decorators(*node, std::move(decorators));
            attach_documentation(*node, std::move(documentation));
            return node;
        }
        if (match(TokenKind::KeywordImm)) {
            auto node = parse_variable_declaration(previous(), true);
            attach_decorators(*node, std::move(decorators));
            attach_documentation(*node, std::move(documentation));
            return node;
        }
        if (match(TokenKind::KeywordFn)) {
            auto node = parse_function_declaration(previous());
            attach_decorators(*node, std::move(decorators));
            attach_documentation(*node, std::move(documentation));
            return node;
        }
        if (match(TokenKind::KeywordStruct)) {
            auto node = parse_struct_declaration(previous(), false);
            attach_decorators(*node, std::move(decorators));
            attach_documentation(*node, std::move(documentation));
            return node;
        }
        if (match(TokenKind::KeywordException)) {
            auto node = parse_struct_declaration(previous(), true);
            attach_decorators(*node, std::move(decorators));
            attach_documentation(*node, std::move(documentation));
            return node;
        }
        if (match(TokenKind::KeywordInterface)) {
            auto node = parse_interface_declaration(previous());
            attach_decorators(*node, std::move(decorators));
            attach_documentation(*node, std::move(documentation));
            return node;
        }
        reject_decorators_on_non_declaration(decorators, "statements");
        reject_documentation_on_non_declaration(documentation, "statements");
        return parse_statement();
    }

    Documentation parse_documentation_comments() {
        Documentation documentation;
        while (match(TokenKind::DocComment)) {
            const Token& token = previous();
            Documentation current_doc = parse_documentation_text(normalize_doc_comment_text(token.lexeme), token.range);
            if (documentation.empty()) {
                documentation = std::move(current_doc);
            } else {
                if (!current_doc.summary.empty()) {
                    if (!documentation.details.empty()) {
                        documentation.details += "\n\n";
                    }
                    documentation.details += current_doc.summary;
                }
                if (!current_doc.details.empty()) {
                    if (!documentation.details.empty()) {
                        documentation.details += "\n\n";
                    }
                    documentation.details += current_doc.details;
                }
                documentation.tags.insert(documentation.tags.end(),
                                          current_doc.tags.begin(),
                                          current_doc.tags.end());
                documentation.range.end = current_doc.range.end;
            }
            skip_boundaries();
        }
        return documentation;
    }

    Documentation parse_documentation_text(const std::string& text, const SourceRange& range) {
        Documentation documentation;
        documentation.range = range;
        std::istringstream stream(text);
        std::string line;
        std::vector<std::string> prose_lines;
        bool seen_tag = false;
        while (std::getline(stream, line)) {
            line = trim_ascii(line);
            if (line.empty()) {
                if (!seen_tag && !prose_lines.empty() && !prose_lines.back().empty()) {
                    prose_lines.push_back("");
                }
                continue;
            }
            if (line[0] == '@') {
                seen_tag = true;
                documentation.tags.push_back(parse_documentation_tag(line, range));
                continue;
            }
            if (!seen_tag) {
                prose_lines.push_back(line);
            } else if (!documentation.tags.empty()) {
                if (!documentation.tags.back().text.empty()) {
                    documentation.tags.back().text += "\n";
                }
                documentation.tags.back().text += line;
            } else {
                prose_lines.push_back(line);
            }
        }

        std::vector<std::string> summary_lines;
        std::vector<std::string> detail_lines;
        bool in_details = false;
        for (const std::string& prose : prose_lines) {
            if (prose.empty()) {
                in_details = true;
                continue;
            }
            (in_details ? detail_lines : summary_lines).push_back(prose);
        }
        documentation.summary = join_lines(summary_lines);
        documentation.details = join_lines(detail_lines);
        return documentation;
    }

    DocumentationTag parse_documentation_tag(const std::string& line, const SourceRange& range) {
        DocumentationTag tag;
        tag.range = range;
        std::string rest = line.substr(1);
        tag.name = to_lower_ascii(first_word(rest));
        if (tag.name == "arg" || tag.name == "param" || tag.name == "parameter") {
            tag.name = "arg";
            tag.subject = first_word(rest);
            tag.type = first_word(rest);
            tag.text = rest;
        } else if (tag.name == "return" || tag.name == "returns") {
            tag.name = "returns";
            tag.type = first_word(rest);
            tag.text = rest;
        } else if (tag.name == "throw" || tag.name == "throws") {
            tag.name = "throws";
            tag.type = first_word(rest);
            tag.text = rest;
        } else if (tag.name == "see") {
            tag.subject = first_word(rest);
            tag.text = rest;
        } else {
            tag.text = rest;
        }
        return tag;
    }

    std::string join_lines(const std::vector<std::string>& lines) {
        std::ostringstream out;
        for (std::size_t i = 0; i < lines.size(); i++) {
            if (i > 0) {
                out << "\n";
            }
            out << lines[i];
        }
        return out.str();
    }

    std::vector<Decorator> parse_decorators() {
        std::vector<Decorator> decorators;
        while (match(TokenKind::At)) {
            Decorator decorator;
            decorator.range.start = previous().range.start;
            Token name;
            if (check(TokenKind::Identifier) || check(TokenKind::KeywordExport)) {
                name = advance();
            } else {
                name = consume(TokenKind::Identifier, "Expected decorator name after '@'");
            }
            decorator.name = name.lexeme;
            decorator.range.end = name.range.end;
            if (match(TokenKind::LeftParen)) {
                int depth = 1;
                while (depth > 0 && !is_at_end()) {
                    if (match(TokenKind::LeftParen)) {
                        depth++;
                    } else if (match(TokenKind::RightParen)) {
                        depth--;
                    } else {
                        advance();
                    }
                }
                decorator.range.end = previous().range.end;
            }
            decorators.push_back(std::move(decorator));
            skip_boundaries();
        }
        return decorators;
    }

    void attach_decorators(Statement& statement, std::vector<Decorator> decorators) {
        if (auto* module = dynamic_cast<ModuleDeclaration*>(&statement)) {
            module->decorators = std::move(decorators);
        } else if (auto* alias = dynamic_cast<TypeAliasDeclaration*>(&statement)) {
            alias->decorators = std::move(decorators);
        } else if (auto* ns = dynamic_cast<NamespaceDeclaration*>(&statement)) {
            ns->decorators = std::move(decorators);
        } else if (auto* var = dynamic_cast<VariableDeclaration*>(&statement)) {
            var->decorators = std::move(decorators);
        } else if (auto* fn = dynamic_cast<FunctionDeclaration*>(&statement)) {
            fn->decorators = std::move(decorators);
        } else if (auto* st = dynamic_cast<StructDeclaration*>(&statement)) {
            st->decorators = std::move(decorators);
        } else if (auto* iface = dynamic_cast<InterfaceDeclaration*>(&statement)) {
            iface->decorators = std::move(decorators);
        }
    }

    void attach_documentation(Statement& statement, Documentation documentation) {
        if (documentation.empty()) {
            return;
        }
        if (auto* module = dynamic_cast<ModuleDeclaration*>(&statement)) {
            module->documentation = std::move(documentation);
        } else if (auto* alias = dynamic_cast<TypeAliasDeclaration*>(&statement)) {
            alias->documentation = std::move(documentation);
        } else if (auto* ns = dynamic_cast<NamespaceDeclaration*>(&statement)) {
            ns->documentation = std::move(documentation);
        } else if (auto* var = dynamic_cast<VariableDeclaration*>(&statement)) {
            var->documentation = std::move(documentation);
        } else if (auto* fn = dynamic_cast<FunctionDeclaration*>(&statement)) {
            fn->documentation = std::move(documentation);
        } else if (auto* st = dynamic_cast<StructDeclaration*>(&statement)) {
            st->documentation = std::move(documentation);
        } else if (auto* iface = dynamic_cast<InterfaceDeclaration*>(&statement)) {
            iface->documentation = std::move(documentation);
        }
    }

    void reject_decorators_on_non_declaration(const std::vector<Decorator>& decorators,
                                              const std::string& target) {
        if (!decorators.empty()) {
            error(current(), "Decorators are not valid on " + target);
        }
    }

    void reject_documentation_on_non_declaration(const Documentation& documentation,
                                                 const std::string& target) {
        if (!documentation.empty()) {
            if (target == "statements") {
                return;
            }
            error(current(), "Docstrings are not valid on " + target);
        }
    }

    static bool has_decorator_name(const std::vector<Decorator>& decorators, const std::string& name) {
        for (const Decorator& decorator : decorators) {
            if (decorator.name == name) {
                return true;
            }
        }
        return false;
    }

    std::unique_ptr<BlockStatement> parse_loop_else_branch(const std::string& loop_name) {
        if (!match(TokenKind::KeywordElse)) {
            return nullptr;
        }
        if (!check(TokenKind::LeftBrace)) {
            error(current(), "Expected '{' after else in " + loop_name + " loop");
            return nullptr;
        }
        return parse_block_statement();
    }

    std::unique_ptr<Expression> identifier_expr(const std::string& name, const Token& token) {
        auto ident = std::make_unique<IdentifierExpression>();
        ident->name = name;
        ident->range = token.range;
        return ident;
    }

    std::unique_ptr<Expression> binary_expr(std::unique_ptr<Expression> left,
                                            TokenKind op,
                                            std::string op_lexeme,
                                            std::unique_ptr<Expression> right,
                                            const SourceRange& range) {
        auto node = std::make_unique<BinaryExpression>();
        node->left = std::move(left);
        node->right = std::move(right);
        node->op.kind = op;
        node->op.lexeme = std::move(op_lexeme);
        node->op.range = range;
        node->range = range;
        return node;
    }

    std::unique_ptr<Expression> parse_match_case_condition() {
        const Token case_token = previous();
        std::unique_ptr<Expression> first = parse_expression();
        if (auto* range = dynamic_cast<BinaryExpression*>(first.get());
            range != nullptr &&
            (range->op.kind == TokenKind::Range || range->op.kind == TokenKind::InclusiveRange)) {
            std::unique_ptr<BinaryExpression> owned(static_cast<BinaryExpression*>(first.release()));
            const bool inclusive = owned->op.kind == TokenKind::InclusiveRange;
            std::unique_ptr<Expression> left_cmp =
                binary_expr(identifier_expr(active_match_temp_, case_token),
                            TokenKind::GreaterEqual, ">=",
                            std::move(owned->left), case_token.range);
            std::unique_ptr<Expression> right_cmp =
                binary_expr(identifier_expr(active_match_temp_, case_token),
                            inclusive ? TokenKind::LessEqual : TokenKind::LeftAngle,
                            inclusive ? "<=" : "<",
                            std::move(owned->right), case_token.range);
            return binary_expr(std::move(left_cmp), TokenKind::AndAnd, "&&", std::move(right_cmp), case_token.range);
        }
        if (auto* range = dynamic_cast<RangeExpression*>(first.get())) {
            std::unique_ptr<RangeExpression> owned(static_cast<RangeExpression*>(first.release()));
            std::unique_ptr<Expression> left_cmp =
                binary_expr(identifier_expr(active_match_temp_, case_token),
                            TokenKind::GreaterEqual, ">=",
                            std::move(owned->start), case_token.range);
            std::unique_ptr<Expression> right_cmp =
                binary_expr(identifier_expr(active_match_temp_, case_token),
                            owned->inclusive ? TokenKind::LessEqual : TokenKind::LeftAngle,
                            owned->inclusive ? "<=" : "<",
                            std::move(owned->end), case_token.range);
            return binary_expr(std::move(left_cmp), TokenKind::AndAnd, "&&", std::move(right_cmp), case_token.range);
        }
        if (match(TokenKind::Range) || match(TokenKind::InclusiveRange)) {
            const Token op = previous();
            std::unique_ptr<Expression> end = parse_expression();
            std::unique_ptr<Expression> left_cmp =
                binary_expr(identifier_expr(active_match_temp_, case_token),
                            TokenKind::GreaterEqual, ">=",
                            std::move(first), case_token.range);
            std::unique_ptr<Expression> right_cmp =
                binary_expr(identifier_expr(active_match_temp_, case_token),
                            op.kind == TokenKind::InclusiveRange ? TokenKind::LessEqual : TokenKind::LeftAngle,
                            op.kind == TokenKind::InclusiveRange ? "<=" : "<",
                            std::move(end), case_token.range);
            return binary_expr(std::move(left_cmp), TokenKind::AndAnd, "&&", std::move(right_cmp), case_token.range);
        }
        return binary_expr(identifier_expr(active_match_temp_, case_token),
                           TokenKind::EqualEqual, "==", std::move(first), case_token.range);
    }

    std::unique_ptr<BlockStatement> parse_match_case_block() {
        auto block = std::make_unique<BlockStatement>();
        block->range.start = current().range.start;
        skip_boundaries();
        while (!check(TokenKind::EndOfFile) &&
               !check(TokenKind::RightBrace) &&
               !check(TokenKind::KeywordCase) &&
               !check(TokenKind::KeywordDefault)) {
            auto statement = parse_declaration();
            if (statement) {
                block->statements.push_back(std::move(statement));
            } else {
                synchronize();
            }
            skip_boundaries();
        }
        block->range.end = previous().range.end;
        return block;
    }

    std::unique_ptr<Expression> combine_with_or(std::vector<std::unique_ptr<Expression>> expressions) {
        if (expressions.empty()) {
            auto literal = std::make_unique<LiteralExpression>();
            Token token;
            token.kind = TokenKind::KeywordFalse;
            token.lexeme = "false";
            literal->token = std::move(token);
            return literal;
        }
        std::unique_ptr<Expression> combined = std::move(expressions.front());
        for (std::size_t i = 1; i < expressions.size(); i++) {
            SourceRange range = combined->range;
            combined = binary_expr(std::move(combined), TokenKind::OrOr, "||", std::move(expressions[i]), range);
        }
        return combined;
    }

    std::unique_ptr<Statement> parse_statement() {
        if (match(TokenKind::KeywordRet)) {
            return parse_return_statement(previous());
        }
        if (match(TokenKind::KeywordFor)) {
            return parse_for_in_statement(previous());
        }
        if (match(TokenKind::KeywordIf)) {
            return parse_if_statement(previous());
        }
        if (match(TokenKind::KeywordElif)) {
            error(previous(), "`elif` must follow `if` or `elif`");
            return parse_if_statement(previous());
        }
        if (match(TokenKind::KeywordWhile)) {
            return parse_while_statement(previous());
        }
        if (match(TokenKind::KeywordDo)) {
            return parse_do_while_statement(previous());
        }
        if (match(TokenKind::KeywordMatch)) {
            return parse_match_statement(previous());
        }
        if (match(TokenKind::KeywordGuard)) {
            return parse_guard_statement(previous());
        }
        if (match(TokenKind::KeywordBreak)) {
            return parse_break_statement(previous());
        }
        if (match(TokenKind::KeywordContinue)) {
            return parse_continue_statement(previous());
        }
        if (match(TokenKind::KeywordThrow)) {
            return parse_throw_statement(previous());
        }
        if (match(TokenKind::KeywordTry)) {
            return parse_try_statement(previous());
        }
        if (match(TokenKind::KeywordLabel)) {
            return parse_label_statement(previous());
        }
        if (match(TokenKind::KeywordGoto)) {
            return parse_goto_statement(previous());
        }
        if (check(TokenKind::LeftBrace)) {
            return parse_block_statement();
        }
        return parse_expression_statement();
    }

    std::unique_ptr<Statement> parse_use_declaration(const Token& start) {
        auto node = std::make_unique<UseDeclaration>();
        node->range.start = start.range.start;
        consume(TokenKind::LeftAngle, "Expected '<' after use");
        while (current().kind != TokenKind::RightAngle && current().kind != TokenKind::EndOfFile) {
            node->module += current().lexeme;
            advance();
        }
        if (node->module.empty()) {
            error(current(), "Expected module name in use declaration");
        }
        consume(TokenKind::RightAngle, "Expected '>' after module name");
        node->range.end = previous().range.end;
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_module_declaration(const Token& start) {
        auto node = std::make_unique<ModuleDeclaration>();
        node->range.start = start.range.start;
        Token name = consume(TokenKind::Identifier, "Expected module name");
        node->name = name.lexeme;
        node->range.end = previous().range.end;
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_export_declaration(const Token& start) {
        auto node = std::make_unique<ExportDeclaration>();
        node->range.start = start.range.start;
        if (!check(TokenKind::Identifier)) {
            error(current(), "Expected exported symbol name after `export`");
            int brace_depth = 0;
            while (!is_at_end()) {
                if (check(TokenKind::LeftBrace)) {
                    brace_depth++;
                    advance();
                    continue;
                }
                if (check(TokenKind::RightBrace) && brace_depth > 0) {
                    brace_depth--;
                    advance();
                    if (brace_depth == 0) {
                        break;
                    }
                    continue;
                }
                if (brace_depth == 0 && is_statement_boundary(current().kind)) {
                    break;
                }
                advance();
            }
            node->range.end = previous().range.end;
            finish_statement();
            return node;
        }
        Token name = advance();
        node->symbol = name.lexeme;
        while (match(TokenKind::Dot)) {
            Token segment = consume(TokenKind::Identifier, "Expected symbol segment after '.'");
            node->symbol += "." + segment.lexeme;
        }
        node->range.end = previous().range.end;
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_type_alias_declaration(const Token& start) {
        auto node = std::make_unique<TypeAliasDeclaration>();
        node->range.start = start.range.start;
        Token name = consume(TokenKind::Identifier, "Expected type alias name");
        node->name = name.lexeme;
        consume(TokenKind::Equal, "Expected '=' in type alias declaration");
        node->target = parse_type();
        node->range.end = previous().range.end;
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_namespace_declaration(const Token& start) {
        auto node = std::make_unique<NamespaceDeclaration>();
        node->range.start = start.range.start;
        Token name = consume(TokenKind::Identifier, "Expected namespace name");
        node->name = name.lexeme;
        consume(TokenKind::LeftBrace, "Expected '{' before namespace body");
        skip_boundaries();
        while (!check(TokenKind::RightBrace) && !is_at_end()) {
            auto declaration = parse_declaration();
            if (declaration) {
                node->declarations.push_back(std::move(declaration));
            } else {
                synchronize();
            }
            skip_boundaries();
        }
        consume(TokenKind::RightBrace, "Expected '}' after namespace body");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Statement> parse_variable_declaration(const Token& start, bool immutable) {
        auto node = std::make_unique<VariableDeclaration>();
        node->immutable = immutable;
        node->range.start = start.range.start;
        Token name = consume(TokenKind::Identifier, "Expected variable name");
        node->name = name.lexeme;
        if (match(TokenKind::Colon)) {
            node->type = parse_type();
        }
        if (match(TokenKind::Equal)) {
            node->initializer = parse_expression();
        }
        node->range.end = previous().range.end;
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_function_declaration(const Token& start) {
        return parse_function_after_keyword(start);
    }

    Parameter parse_parameter(bool keyword_only = false) {
        Parameter parameter;
        parameter.range.start = current().range.start;
        Token name = consume(TokenKind::Identifier, "Expected parameter name");
        parameter.name = name.lexeme;
        parameter.keyword_only = keyword_only;
        if (match(TokenKind::Colon)) {
            parameter.type = parse_type();
        }
        if (match(TokenKind::Equal)) {
            parameter.default_value = parse_expression();
        }
        parameter.range.end = previous().range.end;
        return parameter;
    }

    std::unique_ptr<Statement> parse_struct_declaration(const Token& start, bool is_exception) {
        auto node = std::make_unique<StructDeclaration>();
        node->range.start = start.range.start;
        node->is_exception = is_exception;
        Token name = consume(TokenKind::Identifier, "Expected struct name");
        node->name = name.lexeme;
        if (match(TokenKind::KeywordExtends)) {
            node->parent = parse_type();
        }
        if (match(TokenKind::KeywordImplements)) {
            do {
                node->interfaces.push_back(parse_type());
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::LeftBrace, "Expected '{' before struct body");
        skip_boundaries();
        while (!check(TokenKind::RightBrace) && !is_at_end()) {
            Documentation documentation = parse_documentation_comments();
            std::vector<Decorator> decorators = parse_decorators();
            Modifiers modifiers = parse_modifiers();
            if (match(TokenKind::KeywordFn)) {
                auto method = std::make_unique<StructMethod>();
                method->visibility = modifiers.visibility;
                method->is_static = modifiers.is_static;
                method->range.start = previous().range.start;
                method->function = parse_function_after_keyword(previous());
                if (method->function) {
                    if (has_decorator_name(decorators, "staticmethod")) {
                        method->is_static = true;
                    }
                    method->function->decorators = std::move(decorators);
                    method->function->documentation = std::move(documentation);
                }
                method->range.end = method->function ? method->function->range.end : previous().range.end;
                node->methods.push_back(std::move(method));
            } else {
                reject_decorators_on_non_declaration(decorators, "struct fields");
                if (modifiers.is_static) {
                    error(previous(), "`static` is only valid on struct methods");
                }
                auto field = parse_struct_field(modifiers.visibility);
                field->documentation = std::move(documentation);
                node->fields.push_back(std::move(field));
            }
            skip_boundaries();
        }
        consume(TokenKind::RightBrace, "Expected '}' after struct body");
        node->range.end = previous().range.end;
        return node;
    }

    struct Modifiers {
        Visibility visibility = Visibility::Public;
        bool is_static = false;
    };

    Modifiers parse_modifiers() {
        Modifiers modifiers;
        bool consumed = true;
        while (consumed) {
            consumed = false;
            if (match(TokenKind::KeywordPrivate)) {
                modifiers.visibility = Visibility::Private;
                consumed = true;
            } else if (match(TokenKind::KeywordProtected)) {
                modifiers.visibility = Visibility::Protected;
                consumed = true;
            } else if (match(TokenKind::KeywordPublic)) {
                modifiers.visibility = Visibility::Public;
                consumed = true;
            } else if (match(TokenKind::KeywordStatic)) {
                modifiers.is_static = true;
                consumed = true;
            }
        }
        return modifiers;
    }

    Visibility parse_visibility() {
        if (match(TokenKind::KeywordPrivate)) {
            return Visibility::Private;
        }
        if (match(TokenKind::KeywordProtected)) {
            return Visibility::Protected;
        }
        match(TokenKind::KeywordPublic);
        return Visibility::Public;
    }

    std::unique_ptr<StructField> parse_struct_field(Visibility visibility) {
        auto field = std::make_unique<StructField>();
        field->range.start = current().range.start;
        field->visibility = visibility;
        if (match(TokenKind::KeywordImm)) {
            field->immutable = true;
        } else {
            match(TokenKind::KeywordLet);
        }
        Token name = consume(TokenKind::Identifier, "Expected struct field name");
        field->name = name.lexeme;
        if (match(TokenKind::Colon)) {
            field->type = parse_type();
        }
        if (match(TokenKind::Equal)) {
            field->default_value = parse_expression();
        }
        field->range.end = previous().range.end;
        finish_statement();
        return field;
    }

    std::unique_ptr<FunctionDeclaration> parse_function_after_keyword(const Token& start) {
        auto node = std::make_unique<FunctionDeclaration>();
        node->range.start = start.range.start;
        Token name = consume(TokenKind::Identifier, "Expected function name");
        node->name = name.lexeme;
        consume(TokenKind::LeftParen, "Expected '(' after function name");
        bool keyword_only = false;
        if (!check(TokenKind::RightParen)) {
            do {
                if (match(TokenKind::Star)) {
                    keyword_only = true;
                    continue;
                }
                node->parameters.push_back(parse_parameter(keyword_only));
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightParen, "Expected ')' after function parameters");
        if (match(TokenKind::Arrow) || match(TokenKind::Colon)) {
            node->return_type = parse_type();
        }
        node->body = parse_block_statement();
        node->range.end = node->body ? node->body->range.end : previous().range.end;
        return node;
    }

    std::unique_ptr<Statement> parse_interface_declaration(const Token& start) {
        auto node = std::make_unique<InterfaceDeclaration>();
        node->range.start = start.range.start;
        Token name = consume(TokenKind::Identifier, "Expected interface name");
        node->name = name.lexeme;
        consume(TokenKind::LeftBrace, "Expected '{' before interface body");
        skip_boundaries();
        while (!check(TokenKind::RightBrace) && !is_at_end()) {
            Documentation documentation = parse_documentation_comments();
            auto method = std::make_unique<InterfaceMethod>();
            method->range.start = current().range.start;
            match(TokenKind::KeywordFn);
            Token method_name = consume(TokenKind::Identifier, "Expected interface method name");
            method->name = method_name.lexeme;
            consume(TokenKind::LeftParen, "Expected '(' after interface method name");
            if (!check(TokenKind::RightParen)) {
                do {
                    method->parameters.push_back(parse_parameter());
                } while (match(TokenKind::Comma));
            }
            consume(TokenKind::RightParen, "Expected ')' after interface method parameters");
            if (match(TokenKind::Arrow) || match(TokenKind::Colon)) {
                method->return_type = parse_type();
            }
            method->range.end = previous().range.end;
            method->documentation = std::move(documentation);
            finish_statement();
            node->methods.push_back(std::move(method));
            skip_boundaries();
        }
        consume(TokenKind::RightBrace, "Expected '}' after interface body");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<BlockStatement> parse_block_statement() {
        auto block = std::make_unique<BlockStatement>();
        Token left = consume(TokenKind::LeftBrace, "Expected '{' before block");
        block->range.start = left.range.start;
        skip_boundaries();
        while (!check(TokenKind::RightBrace) && !is_at_end()) {
            auto statement = parse_declaration();
            if (statement) {
                block->statements.push_back(std::move(statement));
            } else {
                synchronize();
            }
            skip_boundaries();
        }
        consume(TokenKind::RightBrace, "Expected '}' after block");
        block->range.end = previous().range.end;
        return block;
    }

    std::unique_ptr<Statement> parse_return_statement(const Token& start) {
        auto node = std::make_unique<ReturnStatement>();
        node->range.start = start.range.start;
        if (!is_statement_boundary(current().kind)) {
            node->value = parse_expression();
        }
        node->range.end = previous().range.end;
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_for_in_statement(const Token& start) {
        auto node = std::make_unique<ForInStatement>();
        node->range.start = start.range.start;
        consume(TokenKind::LeftParen, "Expected '(' after for");
        Token binding = consume(TokenKind::Identifier, "Expected for-loop binding name");
        node->binding = binding.lexeme;
        consume(TokenKind::KeywordIn, "Expected 'in' after for-loop binding");
        node->iterable = parse_expression();
        consume(TokenKind::RightParen, "Expected ')' after for-loop iterable");
        node->body = parse_block_statement();
        node->else_branch = parse_loop_else_branch("for");
        node->range.end = node->body ? node->body->range.end : previous().range.end;
        if (node->else_branch) {
            node->range.end = node->else_branch->range.end;
        }
        return node;
    }

    std::unique_ptr<Statement> parse_if_statement(const Token& start) {
        auto node = std::make_unique<IfStatement>();
        node->range.start = start.range.start;
        consume(TokenKind::LeftParen, "Expected '(' after if/elif");
        node->condition = parse_expression();
        consume(TokenKind::RightParen, "Expected ')' after if/elif condition");
        node->then_branch = parse_block_statement();
        if (match(TokenKind::KeywordElif)) {
            auto else_block = std::make_unique<BlockStatement>();
            else_block->range.start = previous().range.start;
            else_block->statements.push_back(parse_if_statement(previous()));
            else_block->range.end = else_block->statements.back()->range.end;
            node->else_branch = std::move(else_block);
        } else if (match(TokenKind::KeywordElse)) {
            if (check(TokenKind::LeftBrace)) {
                node->else_branch = parse_block_statement();
            } else if (match(TokenKind::KeywordIf) || match(TokenKind::KeywordElif)) {
                auto else_block = std::make_unique<BlockStatement>();
                else_block->range.start = previous().range.start;
                else_block->statements.push_back(parse_if_statement(previous()));
                else_block->range.end = else_block->statements.back()->range.end;
                node->else_branch = std::move(else_block);
            } else {
                error(current(), "Expected '{', `if`, or `elif` after else");
            }
        }
        node->range.end = node->else_branch ? node->else_branch->range.end :
                          (node->then_branch ? node->then_branch->range.end : previous().range.end);
        return node;
    }

    std::unique_ptr<Statement> parse_while_statement(const Token& start) {
        auto node = std::make_unique<WhileStatement>();
        node->range.start = start.range.start;
        consume(TokenKind::LeftParen, "Expected '(' after while");
        node->condition = parse_expression();
        consume(TokenKind::RightParen, "Expected ')' after while condition");
        node->body = parse_block_statement();
        node->else_branch = parse_loop_else_branch("while");
        node->range.end = node->body ? node->body->range.end : previous().range.end;
        if (node->else_branch) {
            node->range.end = node->else_branch->range.end;
        }
        return node;
    }

    std::unique_ptr<Statement> parse_do_while_statement(const Token& start) {
        auto node = std::make_unique<DoWhileStatement>();
        node->range.start = start.range.start;
        node->body = parse_block_statement();
        consume(TokenKind::KeywordWhile, "Expected 'while' after do-block");
        consume(TokenKind::LeftParen, "Expected '(' after while in do-while");
        node->condition = parse_expression();
        consume(TokenKind::RightParen, "Expected ')' after do-while condition");
        node->else_branch = parse_loop_else_branch("do-while");
        node->range.end = previous().range.end;
        if (node->else_branch) {
            node->range.end = node->else_branch->range.end;
        }
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_match_statement(const Token& start) {
        consume(TokenKind::LeftParen, "Expected '(' after match");
        active_match_temp_ = "__match_" + std::to_string(generated_name_++);
        std::unique_ptr<Expression> match_value = parse_expression();
        consume(TokenKind::RightParen, "Expected ')' after match expression");
        consume(TokenKind::LeftBrace, "Expected '{' after match expression");

        struct MatchCase {
            std::vector<std::unique_ptr<Expression>> conditions;
            std::unique_ptr<BlockStatement> body;
        };
        std::vector<MatchCase> cases;
        std::vector<std::unique_ptr<Expression>> pending_conditions;
        std::unique_ptr<BlockStatement> default_block;

        skip_boundaries();
        while (!check(TokenKind::RightBrace) && !check(TokenKind::EndOfFile)) {
            if (match(TokenKind::KeywordCase)) {
                pending_conditions.push_back(parse_match_case_condition());
                consume(TokenKind::Colon, "Expected ':' after case pattern");
                skip_boundaries();
                if (check(TokenKind::KeywordCase) || check(TokenKind::KeywordDefault) || check(TokenKind::RightBrace)) {
                    continue;
                }
                MatchCase item;
                item.conditions = std::move(pending_conditions);
                item.body = parse_match_case_block();
                cases.push_back(std::move(item));
                skip_boundaries();
                continue;
            }
            if (match(TokenKind::KeywordDefault)) {
                consume(TokenKind::Colon, "Expected ':' after default");
                default_block = parse_match_case_block();
                skip_boundaries();
                continue;
            }
            error(current(), "Expected `case` or `default` in match");
            advance();
            skip_boundaries();
        }
        consume(TokenKind::RightBrace, "Expected '}' after match body");
        if (!pending_conditions.empty()) {
            MatchCase item;
            item.conditions = std::move(pending_conditions);
            item.body = std::make_unique<BlockStatement>();
            item.body->range.start = start.range.start;
            item.body->range.end = start.range.end;
            cases.push_back(std::move(item));
        }

        auto out = std::make_unique<BlockStatement>();
        out->range.start = start.range.start;

        const std::string temp_name = active_match_temp_;
        auto binding = std::make_unique<VariableDeclaration>();
        binding->immutable = true;
        binding->name = temp_name;
        binding->initializer = std::move(match_value);
        binding->range.start = start.range.start;
        binding->range.end = previous().range.end;
        out->statements.push_back(std::move(binding));

        std::unique_ptr<IfStatement> first_if;
        IfStatement* tail = nullptr;
        for (auto& item : cases) {
            auto node = std::make_unique<IfStatement>();
            node->condition = combine_with_or(std::move(item.conditions));
            node->then_branch = std::move(item.body);
            if (!first_if) {
                tail = node.get();
                first_if = std::move(node);
            } else {
                auto else_block = std::make_unique<BlockStatement>();
                else_block->statements.push_back(std::move(node));
                tail->else_branch = std::move(else_block);
                tail = dynamic_cast<IfStatement*>(tail->else_branch->statements.back().get());
            }
        }

        if (first_if) {
            if (default_block) {
                tail->else_branch = std::move(default_block);
            }
            out->statements.push_back(std::move(first_if));
        } else if (default_block) {
            for (auto& statement : default_block->statements) {
                out->statements.push_back(std::move(statement));
            }
        }
        out->range.end = previous().range.end;
        active_match_temp_.clear();
        return out;
    }

    std::unique_ptr<Statement> parse_guard_statement(const Token& start) {
        consume(TokenKind::LeftParen, "Expected '(' after guard");
        std::unique_ptr<Expression> condition = parse_expression();
        consume(TokenKind::RightParen, "Expected ')' after guard condition");

        auto stmt = std::make_unique<IfStatement>();
        stmt->range.start = start.range.start;
        stmt->condition = std::move(condition);
        stmt->then_branch = std::make_unique<BlockStatement>();

        if (match(TokenKind::Comma)) {
            auto ret = std::make_unique<ReturnStatement>();
            ret->value = parse_expression();
            stmt->then_branch->statements.push_back(std::move(ret));
            stmt->range.end = previous().range.end;
            finish_statement();
            return stmt;
        }

        if (match(TokenKind::KeywordElse)) {
            if (!check(TokenKind::LeftBrace)) {
                error(current(), "Expected '{' after guard else");
            } else {
                stmt->else_branch = parse_block_statement();
                stmt->range.end = stmt->else_branch->range.end;
            }
            return stmt;
        }

        auto ret = std::make_unique<ReturnStatement>();
        stmt->then_branch->statements.push_back(std::move(ret));
        stmt->range.end = previous().range.end;
        finish_statement();
        return stmt;
    }

    std::unique_ptr<Statement> parse_break_statement(const Token& start) {
        auto node = std::make_unique<BreakStatement>();
        node->range = start.range;
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_continue_statement(const Token& start) {
        auto node = std::make_unique<ContinueStatement>();
        node->range = start.range;
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_throw_statement(const Token& start) {
        auto node = std::make_unique<ThrowStatement>();
        node->range.start = start.range.start;
        if (!is_statement_boundary(current().kind)) {
            node->value = parse_expression();
        }
        node->range.end = previous().range.end;
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_try_statement(const Token& start) {
        auto node = std::make_unique<TryStatement>();
        node->range.start = start.range.start;
        node->body = parse_block_statement();
        if (match(TokenKind::KeywordCatch)) {
            if (match(TokenKind::LeftParen)) {
                Token binding = consume(TokenKind::Identifier, "Expected catch binding name");
                node->catch_binding = binding.lexeme;
                consume(TokenKind::RightParen, "Expected ')' after catch binding");
            }
            node->catch_body = parse_block_statement();
        }
        if (match(TokenKind::KeywordFinally)) {
            node->finally_body = parse_block_statement();
        }
        if (!node->catch_body && !node->finally_body) {
            error(previous(), "Expected catch or finally after try block");
        }
        node->range.end = node->finally_body ? node->finally_body->range.end :
                          (node->catch_body ? node->catch_body->range.end :
                           (node->body ? node->body->range.end : previous().range.end));
        return node;
    }

    std::unique_ptr<Statement> parse_label_statement(const Token& start) {
        auto node = std::make_unique<LabelStatement>();
        node->range.start = start.range.start;
        Token name = consume(TokenKind::Identifier, "Expected label name");
        node->name = name.lexeme;
        node->range.end = name.range.end;
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_goto_statement(const Token& start) {
        auto node = std::make_unique<GotoStatement>();
        node->range.start = start.range.start;
        Token name = consume(TokenKind::Identifier, "Expected goto label name");
        node->label = name.lexeme;
        node->range.end = name.range.end;
        finish_statement();
        return node;
    }

    std::unique_ptr<Statement> parse_expression_statement() {
        auto node = std::make_unique<ExpressionStatement>();
        node->range.start = current().range.start;
        node->expression = parse_expression();
        node->range.end = previous().range.end;
        finish_statement();
        return node;
    }

    TypeRef parse_type_atom() {
        TypeRef type;
        type.range.start = current().range.start;
        if (match(TokenKind::LeftBracket)) {
            type.name = "Tuple";
            type.bracketed = true;
            if (!check(TokenKind::RightBracket)) {
                do {
                    type.generic_arguments.push_back(parse_type());
                } while (match(TokenKind::Comma));
            }
            consume(TokenKind::RightBracket, "Expected ']' after bracketed type");
        } else {
            Token name = consume(TokenKind::Identifier, "Expected type name");
            type.name = name.lexeme;
            while (match(TokenKind::Dot)) {
                Token segment = consume(TokenKind::Identifier, "Expected type name segment after '.'");
                type.name += ".";
                type.name += segment.lexeme;
            }
            if (match(TokenKind::LeftAngle)) {
                do {
                    type.generic_arguments.push_back(parse_type());
                } while (match(TokenKind::Comma));
                consume(TokenKind::RightAngle, "Expected '>' after generic type arguments");
            }
        }
        if (match(TokenKind::Question)) {
            type.optional = true;
        }
        type.range.end = previous().range.end;
        return type;
    }

    TypeRef parse_type() {
        TypeRef first = parse_type_atom();
        if (!match(TokenKind::Pipe)) {
            return first;
        }

        TypeRef union_type;
        union_type.name = "Union";
        union_type.range.start = first.range.start;
        union_type.union_members.push_back(std::move(first));
        do {
            union_type.union_members.push_back(parse_type_atom());
        } while (match(TokenKind::Pipe));
        if (match(TokenKind::Question)) {
            union_type.optional = true;
        }
        union_type.range.end = previous().range.end;
        return union_type;
    }

    std::unique_ptr<Expression> parse_expression(int min_precedence = static_cast<int>(Precedence::Assignment)) {
        auto left = parse_prefix_expression();

        while (true) {
            if (match(TokenKind::LeftParen)) {
                left = finish_call_expression(std::move(left));
                continue;
            }
            if (match(TokenKind::Dot)) {
                left = finish_member_expression(std::move(left));
                continue;
            }
            if (match(TokenKind::LeftBracket)) {
                left = finish_index_expression(std::move(left));
                continue;
            }
            if (can_implicit_call(left.get()) && starts_implicit_call_argument(current().kind)) {
                left = finish_implicit_call_expression(std::move(left));
                continue;
            }

            const int op_precedence = precedence(current().kind);
            if (op_precedence < min_precedence || op_precedence == static_cast<int>(Precedence::None)) {
                break;
            }

            Token op = advance();
            const int next_precedence = is_assignment(op.kind) ? op_precedence : op_precedence + 1;
            auto right = parse_expression(next_precedence);

            if (op.kind == TokenKind::Range || op.kind == TokenKind::InclusiveRange) {
                auto range = std::make_unique<RangeExpression>();
                range->start = std::move(left);
                range->end = std::move(right);
                range->inclusive = op.kind == TokenKind::InclusiveRange;
                if (match(TokenKind::DoubleColon)) {
                    range->step = parse_expression(static_cast<int>(Precedence::Range) + 1);
                }
                range->range = range->step ? join(range->start->range, range->step->range)
                                           : join(range->start->range, range->end->range);
                left = std::move(range);
            } else if (is_assignment(op.kind)) {
                auto assignment = std::make_unique<AssignmentExpression>();
                assignment->op = op;
                assignment->target = std::move(left);
                assignment->value = std::move(right);
                assignment->range = join(assignment->target->range, assignment->value->range);
                left = std::move(assignment);
            } else {
                auto binary = std::make_unique<BinaryExpression>();
                binary->op = op;
                binary->left = std::move(left);
                binary->right = std::move(right);
                binary->range = join(binary->left->range, binary->right->range);
                left = std::move(binary);
            }
        }

        return left;
    }

    bool can_implicit_call(const Expression* expr) const {
        return dynamic_cast<const IdentifierExpression*>(expr) != nullptr ||
               dynamic_cast<const MemberExpression*>(expr) != nullptr;
    }

    bool looks_like_function_expression() const {
        if (!check(TokenKind::LeftParen)) {
            return false;
        }
        int depth = 0;
        std::size_t i = index_;
        while (i < tokens_.size()) {
            const TokenKind kind = tokens_[i].kind;
            if (kind == TokenKind::LeftParen) {
                depth++;
            } else if (kind == TokenKind::RightParen) {
                depth--;
                if (depth == 0) {
                    return i + 1 < tokens_.size() && tokens_[i + 1].kind == TokenKind::FatArrow;
                }
            } else if (kind == TokenKind::Newline && depth == 1) {
                return false;
            }
            i++;
        }
        return false;
    }

    std::unique_ptr<Expression> parse_prefix_expression() {
        if (match(TokenKind::Bang) || match(TokenKind::Minus) || match(TokenKind::Plus)) {
            Token op = previous();
            auto node = std::make_unique<UnaryExpression>();
            node->range.start = op.range.start;
            node->op = op;
            node->operand = parse_expression(static_cast<int>(Precedence::Prefix));
            node->range.end = node->operand ? node->operand->range.end : op.range.end;
            return node;
        }

        return parse_primary_expression();
    }

    std::unique_ptr<Expression> parse_primary_expression() {
        if (looks_like_function_expression()) {
            return parse_function_expression();
        }
        if (check(TokenKind::Identifier) &&
            (to_lower_ascii(current().lexeme) == "include" || to_lower_ascii(current().lexeme) == "import") &&
            peek(1).kind == TokenKind::LeftAngle) {
            const Token bad = advance();
            error(bad, "Use `use <Module>` for imports; `" + bad.lexeme + " <...>` is not valid syntax");
            auto node = std::make_unique<LiteralExpression>();
            node->token = bad;
            node->range = bad.range;
            return node;
        }
        if (check(TokenKind::Identifier) && current().lexeme == "set" && peek(1).kind == TokenKind::LeftBrace) {
            Token start = advance();
            advance();
            return parse_set_expression(start);
        }
        if (check(TokenKind::Identifier) && current().lexeme == "map" && peek(1).kind == TokenKind::LeftBrace) {
            Token start = advance();
            advance();
            return parse_map_expression(start);
        }
        if (check(TokenKind::Identifier) && current().lexeme == "vec" && peek(1).kind == TokenKind::LeftBracket) {
            Token start = advance();
            advance();
            return parse_vector_expression(start);
        }
        if (check(TokenKind::Identifier) && current().lexeme == "mat" && peek(1).kind == TokenKind::LeftBracket) {
            Token start = advance();
            advance();
            return parse_matrix_expression(start);
        }
        if (match(TokenKind::LeftBrace)) {
            return parse_map_expression(previous());
        }
        if (match(TokenKind::Identifier)) {
            auto node = std::make_unique<IdentifierExpression>();
            node->name = previous().lexeme;
            node->range = previous().range;
            return node;
        }
        if (match(TokenKind::Integer) ||
            match(TokenKind::Float) ||
            match(TokenKind::String) ||
            match(TokenKind::Char) ||
            match(TokenKind::KeywordTrue) ||
            match(TokenKind::KeywordFalse) ||
            match(TokenKind::KeywordNull)) {
            auto node = std::make_unique<LiteralExpression>();
            node->token = previous();
            node->range = previous().range;
            return node;
        }
        if (match(TokenKind::LeftParen)) {
            const SourceLocation start = previous().range.start;
            auto expr = parse_expression();
            consume(TokenKind::RightParen, "Expected ')' after expression");
            if (expr) {
                expr->range.start = start;
                expr->range.end = previous().range.end;
            }
            return expr;
        }
        if (match(TokenKind::LeftBracket)) {
            return parse_list_expression(previous());
        }

        if (check(TokenKind::KeywordUse)) {
            error(current(), "`use <Module>` is only valid at declaration level; it cannot appear inside an expression");
        } else if (check(TokenKind::KeywordFn)) {
            error(current(), "Function declarations must appear as statements (`fn name(...) { ... }`), not inline expressions");
        } else {
            std::ostringstream rendered;
            rendered << "Expected expression (found `" << current().lexeme << "` as "
                     << token_kind_name(current().kind) << ")";
            error(current(), rendered.str());
        }
        auto node = std::make_unique<LiteralExpression>();
        node->token = current();
        node->range = current().range;
        if (!is_at_end()) {
            advance();
        }
        return node;
    }

    std::unique_ptr<Expression> parse_function_expression() {
        auto node = std::make_unique<FunctionExpression>();
        Token start = consume(TokenKind::LeftParen, "Expected '(' before inline function parameters");
        node->range.start = start.range.start;
        if (!check(TokenKind::RightParen)) {
            do {
                node->parameters.push_back(parse_parameter());
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightParen, "Expected ')' after inline function parameters");
        consume(TokenKind::FatArrow, "Expected '=>' after inline function parameters");
        node->generated_name = "lambdaInline" + std::to_string(generated_name_++);
        if (check(TokenKind::LeftBrace)) {
            node->body = parse_block_statement();
            node->range.end = node->body ? node->body->range.end : previous().range.end;
            return node;
        }
        auto body = std::make_unique<BlockStatement>();
        body->range.start = current().range.start;
        auto ret = std::make_unique<ReturnStatement>();
        ret->range.start = current().range.start;
        ret->value = parse_expression();
        ret->range.end = ret->value ? ret->value->range.end : previous().range.end;
        body->statements.push_back(std::move(ret));
        body->range.end = previous().range.end;
        node->body = std::move(body);
        node->range.end = node->body->range.end;
        return node;
    }

    std::unique_ptr<Expression> parse_list_expression(const Token& start) {
        auto node = std::make_unique<ListExpression>();
        node->range.start = start.range.start;
        skip_boundaries();
        if (!check(TokenKind::RightBracket)) {
            do {
                node->elements.push_back(parse_expression());
                skip_boundaries();
                if (parse_generator_tail(node->generator_binding,
                                         node->generator_iterable,
                                         node->generator_filter)) {
                    break;
                }
            } while (match(TokenKind::Comma) && (skip_boundaries(), true));
        }
        consume(TokenKind::RightBracket, "Expected ']' after list literal");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Expression> parse_map_expression(const Token& start) {
        auto node = std::make_unique<MapExpression>();
        node->range.start = start.range.start;
        skip_boundaries();
        if (!check(TokenKind::RightBrace)) {
            do {
                MapEntry entry;
                entry.range.start = current().range.start;
                entry.key = parse_expression();
                consume(TokenKind::Colon, "Expected ':' between map key and value");
                entry.value = parse_expression();
                entry.range.end = previous().range.end;
                node->entries.push_back(std::move(entry));
                skip_boundaries();
                if (parse_generator_tail(node->generator_binding,
                                         node->generator_iterable,
                                         node->generator_filter)) {
                    break;
                }
            } while (match(TokenKind::Comma) && (skip_boundaries(), true));
        }
        consume(TokenKind::RightBrace, "Expected '}' after map literal");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Expression> parse_set_expression(const Token& start) {
        auto node = std::make_unique<SetExpression>();
        node->range.start = start.range.start;
        skip_boundaries();
        if (!check(TokenKind::RightBrace)) {
            do {
                node->elements.push_back(parse_expression());
                skip_boundaries();
                if (parse_generator_tail(node->generator_binding,
                                         node->generator_iterable,
                                         node->generator_filter)) {
                    break;
                }
            } while (match(TokenKind::Comma) && (skip_boundaries(), true));
        }
        consume(TokenKind::RightBrace, "Expected '}' after set literal");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Expression> parse_vector_expression(const Token& start) {
        auto node = std::make_unique<VectorExpression>();
        node->range.start = start.range.start;
        skip_boundaries();
        if (!check(TokenKind::RightBracket)) {
            do {
                node->elements.push_back(parse_expression());
                skip_boundaries();
                if (parse_generator_tail(node->generator_binding,
                                         node->generator_iterable,
                                         node->generator_filter)) {
                    break;
                }
            } while (match(TokenKind::Comma) && (skip_boundaries(), true));
        }
        consume(TokenKind::RightBracket, "Expected ']' after vector literal");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Expression> parse_matrix_expression(const Token& start) {
        auto node = std::make_unique<MatrixExpression>();
        node->range.start = start.range.start;
        skip_boundaries();
        if (!check(TokenKind::RightBracket)) {
            do {
                node->rows.push_back(parse_expression());
                skip_boundaries();
                if (parse_generator_tail(node->generator_binding,
                                         node->generator_iterable,
                                         node->generator_filter)) {
                    break;
                }
            } while (match(TokenKind::Comma) && (skip_boundaries(), true));
        }
        consume(TokenKind::RightBracket, "Expected ']' after matrix literal");
        node->range.end = previous().range.end;
        return node;
    }

    bool parse_generator_tail(std::string& binding,
                              std::unique_ptr<Expression>& iterable,
                              std::unique_ptr<Expression>& filter) {
        if (!match(TokenKind::KeywordFor)) {
            return false;
        }
        Token name = consume(TokenKind::Identifier, "Expected generator binding name after `for`");
        binding = name.lexeme;
        consume(TokenKind::KeywordIn, "Expected `in` after generator binding");
        iterable = parse_expression();
        if (match(TokenKind::KeywordIf)) {
            filter = parse_expression();
        }
        skip_boundaries();
        return true;
    }

    std::unique_ptr<Expression> finish_call_expression(std::unique_ptr<Expression> callee) {
        auto node = std::make_unique<CallExpression>();
        node->range.start = callee->range.start;
        node->callee = std::move(callee);
        if (!check(TokenKind::RightParen)) {
            do {
                CallArgument argument;
                argument.range.start = current().range.start;
                if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Equal) {
                    Token name = advance();
                    advance();
                    argument.name = name.lexeme;
                    argument.value = parse_expression();
                } else if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Colon) {
                    Token name = advance();
                    Token separator = advance();
                    error(separator, "Keyword arguments use '=' instead of ':'");
                    argument.name = name.lexeme;
                    argument.value = parse_expression();
                } else {
                    argument.value = parse_expression();
                }
                argument.range.end = argument.value ? argument.value->range.end : previous().range.end;
                node->arguments.push_back(std::move(argument));
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightParen, "Expected ')' after call arguments");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Expression> finish_implicit_call_expression(std::unique_ptr<Expression> callee) {
        auto node = std::make_unique<CallExpression>();
        node->range.start = callee->range.start;
        node->callee = std::move(callee);
        node->implicit = true;
        do {
            CallArgument argument;
            argument.range.start = current().range.start;
            argument.value = parse_expression();
            argument.range.end = argument.value ? argument.value->range.end : previous().range.end;
            node->arguments.push_back(std::move(argument));
        } while (match(TokenKind::Comma) && !is_statement_boundary(current().kind));
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Expression> finish_member_expression(std::unique_ptr<Expression> object) {
        auto node = std::make_unique<MemberExpression>();
        node->range.start = object->range.start;
        node->object = std::move(object);
        Token member = consume(TokenKind::Identifier, "Expected member name after '.'");
        node->member = member.lexeme;
        node->range.end = member.range.end;
        return node;
    }

    std::unique_ptr<Expression> finish_index_expression(std::unique_ptr<Expression> object) {
        auto node = std::make_unique<IndexExpression>();
        node->range.start = object->range.start;
        node->object = std::move(object);
        node->index = parse_expression();
        consume(TokenKind::RightBracket, "Expected ']' after index expression");
        node->range.end = previous().range.end;
        return node;
    }

    std::vector<Token> tokens_;
    std::size_t index_ = 0;
    std::size_t generated_name_ = 0;
    std::string active_match_temp_;
    ParseResult result_;
};

} // namespace

ParseResult parse_tokens(std::vector<Token> tokens) {
    return Parser(std::move(tokens)).run();
}

ParseResult parse(std::string_view source) {
    TokenizeResult tokenized = tokenize(source);
    ParseResult parsed = parse_tokens(std::move(tokenized.tokens));
    parsed.tokenize_diagnostics = std::move(tokenized.diagnostics);
    return parsed;
}

} // namespace axiom
