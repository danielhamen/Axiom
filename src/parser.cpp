#include "parse.hpp"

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

SourceRange join(SourceRange start, SourceRange end) {
    SourceRange range;
    range.start = start.start;
    range.end = end.end;
    return range;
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
        error(current(), message);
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
                case TokenKind::KeywordNamespace:
                case TokenKind::KeywordLet:
                case TokenKind::KeywordImm:
                case TokenKind::KeywordStatic:
                case TokenKind::KeywordFn:
                case TokenKind::KeywordStruct:
                case TokenKind::KeywordInterface:
                case TokenKind::KeywordFor:
                case TokenKind::KeywordRet:
                case TokenKind::KeywordTry:
                case TokenKind::KeywordThrow:
                case TokenKind::KeywordWhile:
                case TokenKind::KeywordIf:
                    return;
                default:
                    advance();
                    break;
            }
        }
    }

    std::unique_ptr<Statement> parse_declaration() {
        skip_boundaries();
        if (match(TokenKind::KeywordUse)) {
            return parse_use_declaration(previous());
        }
        if (match(TokenKind::KeywordModule)) {
            return parse_module_declaration(previous());
        }
        if (match(TokenKind::KeywordNamespace)) {
            return parse_namespace_declaration(previous());
        }
        if (match(TokenKind::KeywordLet)) {
            return parse_variable_declaration(previous(), false);
        }
        if (match(TokenKind::KeywordImm)) {
            return parse_variable_declaration(previous(), true);
        }
        if (match(TokenKind::KeywordFn)) {
            return parse_function_declaration(previous());
        }
        if (match(TokenKind::KeywordStruct)) {
            return parse_struct_declaration(previous());
        }
        if (match(TokenKind::KeywordInterface)) {
            return parse_interface_declaration(previous());
        }
        return parse_statement();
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
        if (match(TokenKind::KeywordWhile)) {
            return parse_while_statement(previous());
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

    std::unique_ptr<Statement> parse_struct_declaration(const Token& start) {
        auto node = std::make_unique<StructDeclaration>();
        node->range.start = start.range.start;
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
            Modifiers modifiers = parse_modifiers();
            if (match(TokenKind::KeywordFn)) {
                auto method = std::make_unique<StructMethod>();
                method->visibility = modifiers.visibility;
                method->is_static = modifiers.is_static;
                method->range.start = previous().range.start;
                method->function = parse_function_after_keyword(previous());
                method->range.end = method->function ? method->function->range.end : previous().range.end;
                node->methods.push_back(std::move(method));
            } else {
                if (modifiers.is_static) {
                    error(previous(), "`static` is only valid on struct methods");
                }
                node->fields.push_back(parse_struct_field(modifiers.visibility));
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
        node->range.end = node->body ? node->body->range.end : previous().range.end;
        return node;
    }

    std::unique_ptr<Statement> parse_if_statement(const Token& start) {
        auto node = std::make_unique<IfStatement>();
        node->range.start = start.range.start;
        consume(TokenKind::LeftParen, "Expected '(' after if");
        node->condition = parse_expression();
        consume(TokenKind::RightParen, "Expected ')' after if condition");
        node->then_branch = parse_block_statement();
        if (match(TokenKind::KeywordElse)) {
            if (check(TokenKind::LeftBrace)) {
                node->else_branch = parse_block_statement();
            } else {
                error(current(), "Expected '{' after else");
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
        node->range.end = node->body ? node->body->range.end : previous().range.end;
        return node;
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

    TypeRef parse_type() {
        TypeRef type;
        type.range.start = current().range.start;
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
        if (match(TokenKind::Question)) {
            type.optional = true;
        }
        type.range.end = previous().range.end;
        return type;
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

        error(current(), "Expected expression");
        auto node = std::make_unique<LiteralExpression>();
        node->token = current();
        node->range = current().range;
        if (!is_at_end()) {
            advance();
        }
        return node;
    }

    std::unique_ptr<Expression> parse_list_expression(const Token& start) {
        auto node = std::make_unique<ListExpression>();
        node->range.start = start.range.start;
        if (!check(TokenKind::RightBracket)) {
            do {
                node->elements.push_back(parse_expression());
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightBracket, "Expected ']' after list literal");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Expression> parse_map_expression(const Token& start) {
        auto node = std::make_unique<MapExpression>();
        node->range.start = start.range.start;
        if (!check(TokenKind::RightBrace)) {
            do {
                MapEntry entry;
                entry.range.start = current().range.start;
                entry.key = parse_expression();
                consume(TokenKind::Colon, "Expected ':' between map key and value");
                entry.value = parse_expression();
                entry.range.end = previous().range.end;
                node->entries.push_back(std::move(entry));
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightBrace, "Expected '}' after map literal");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Expression> parse_set_expression(const Token& start) {
        auto node = std::make_unique<SetExpression>();
        node->range.start = start.range.start;
        if (!check(TokenKind::RightBrace)) {
            do {
                node->elements.push_back(parse_expression());
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightBrace, "Expected '}' after set literal");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Expression> parse_vector_expression(const Token& start) {
        auto node = std::make_unique<VectorExpression>();
        node->range.start = start.range.start;
        if (!check(TokenKind::RightBracket)) {
            do {
                node->elements.push_back(parse_expression());
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightBracket, "Expected ']' after vector literal");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Expression> parse_matrix_expression(const Token& start) {
        auto node = std::make_unique<MatrixExpression>();
        node->range.start = start.range.start;
        if (!check(TokenKind::RightBracket)) {
            do {
                node->rows.push_back(parse_expression());
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightBracket, "Expected ']' after matrix literal");
        node->range.end = previous().range.end;
        return node;
    }

    std::unique_ptr<Expression> finish_call_expression(std::unique_ptr<Expression> callee) {
        auto node = std::make_unique<CallExpression>();
        node->range.start = callee->range.start;
        node->callee = std::move(callee);
        if (!check(TokenKind::RightParen)) {
            do {
                CallArgument argument;
                argument.range.start = current().range.start;
                if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Colon) {
                    Token name = advance();
                    advance();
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
