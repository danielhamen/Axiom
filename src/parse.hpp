#pragma once

#include "tokenizer.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace axiom {

enum class AstKind {
    Program,
    UseDeclaration,
    ModuleDeclaration,
    NamespaceDeclaration,
    VariableDeclaration,
    FunctionDeclaration,
    StructDeclaration,
    StructField,
    StructMethod,
    InterfaceDeclaration,
    InterfaceMethod,
    BlockStatement,
    ReturnStatement,
    ForInStatement,
    IfStatement,
    WhileStatement,
    BreakStatement,
    ContinueStatement,
    ThrowStatement,
    TryStatement,
    LabelStatement,
    GotoStatement,
    ExpressionStatement,
    IdentifierExpression,
    LiteralExpression,
    UnaryExpression,
    BinaryExpression,
    AssignmentExpression,
    CallExpression,
    MemberExpression,
    IndexExpression,
    ListExpression,
    MapExpression,
    SetExpression,
    VectorExpression,
    MatrixExpression,
    RangeExpression,
};

struct AstNode {
    AstKind kind;
    SourceRange range{};

    explicit AstNode(AstKind node_kind) : kind(node_kind) {}
    virtual ~AstNode() = default;
};

struct Expression : AstNode {
    explicit Expression(AstKind node_kind) : AstNode(node_kind) {}
};

struct Statement : AstNode {
    explicit Statement(AstKind node_kind) : AstNode(node_kind) {}
};

struct TypeRef {
    std::string name;
    std::vector<TypeRef> generic_arguments;
    bool optional = false;
    SourceRange range{};
};

struct Program : AstNode {
    std::vector<std::unique_ptr<Statement>> declarations;

    Program() : AstNode(AstKind::Program) {}
};

struct UseDeclaration : Statement {
    std::string module;

    UseDeclaration() : Statement(AstKind::UseDeclaration) {}
};

struct ModuleDeclaration : Statement {
    std::string name;

    ModuleDeclaration() : Statement(AstKind::ModuleDeclaration) {}
};

struct NamespaceDeclaration : Statement {
    std::string name;
    std::vector<std::unique_ptr<Statement>> declarations;

    NamespaceDeclaration() : Statement(AstKind::NamespaceDeclaration) {}
};

struct VariableDeclaration : Statement {
    bool immutable = false;
    std::string name;
    std::optional<TypeRef> type;
    std::unique_ptr<Expression> initializer;

    VariableDeclaration() : Statement(AstKind::VariableDeclaration) {}
};

struct Parameter {
    std::string name;
    std::optional<TypeRef> type;
    std::unique_ptr<Expression> default_value;
    bool keyword_only = false;
    SourceRange range{};
};

struct BlockStatement : Statement {
    std::vector<std::unique_ptr<Statement>> statements;

    BlockStatement() : Statement(AstKind::BlockStatement) {}
};

struct FunctionDeclaration : Statement {
    std::string name;
    std::vector<Parameter> parameters;
    std::optional<TypeRef> return_type;
    std::unique_ptr<BlockStatement> body;

    FunctionDeclaration() : Statement(AstKind::FunctionDeclaration) {}
};

enum class Visibility {
    Public,
    Private,
    Protected,
};

struct StructField : AstNode {
    bool immutable = false;
    Visibility visibility = Visibility::Public;
    std::string name;
    std::optional<TypeRef> type;
    std::unique_ptr<Expression> default_value;

    StructField() : AstNode(AstKind::StructField) {}
};

struct StructMethod : AstNode {
    Visibility visibility = Visibility::Public;
    bool is_static = false;
    std::unique_ptr<FunctionDeclaration> function;

    StructMethod() : AstNode(AstKind::StructMethod) {}
};

struct StructDeclaration : Statement {
    std::string name;
    std::optional<TypeRef> parent;
    std::vector<TypeRef> interfaces;
    std::vector<std::unique_ptr<StructField>> fields;
    std::vector<std::unique_ptr<StructMethod>> methods;

    StructDeclaration() : Statement(AstKind::StructDeclaration) {}
};

struct InterfaceMethod : AstNode {
    std::string name;
    std::vector<Parameter> parameters;
    std::optional<TypeRef> return_type;

    InterfaceMethod() : AstNode(AstKind::InterfaceMethod) {}
};

struct InterfaceDeclaration : Statement {
    std::string name;
    std::vector<std::unique_ptr<InterfaceMethod>> methods;

    InterfaceDeclaration() : Statement(AstKind::InterfaceDeclaration) {}
};

struct ReturnStatement : Statement {
    std::unique_ptr<Expression> value;

    ReturnStatement() : Statement(AstKind::ReturnStatement) {}
};

struct ForInStatement : Statement {
    std::string binding;
    std::unique_ptr<Expression> iterable;
    std::unique_ptr<BlockStatement> body;

    ForInStatement() : Statement(AstKind::ForInStatement) {}
};

struct IfStatement : Statement {
    std::unique_ptr<Expression> condition;
    std::unique_ptr<BlockStatement> then_branch;
    std::unique_ptr<BlockStatement> else_branch;

    IfStatement() : Statement(AstKind::IfStatement) {}
};

struct WhileStatement : Statement {
    std::unique_ptr<Expression> condition;
    std::unique_ptr<BlockStatement> body;

    WhileStatement() : Statement(AstKind::WhileStatement) {}
};

struct BreakStatement : Statement {
    BreakStatement() : Statement(AstKind::BreakStatement) {}
};

struct ContinueStatement : Statement {
    ContinueStatement() : Statement(AstKind::ContinueStatement) {}
};

struct ThrowStatement : Statement {
    std::unique_ptr<Expression> value;

    ThrowStatement() : Statement(AstKind::ThrowStatement) {}
};

struct TryStatement : Statement {
    std::unique_ptr<BlockStatement> body;
    std::string catch_binding;
    std::unique_ptr<BlockStatement> catch_body;
    std::unique_ptr<BlockStatement> finally_body;

    TryStatement() : Statement(AstKind::TryStatement) {}
};

struct LabelStatement : Statement {
    std::string name;

    LabelStatement() : Statement(AstKind::LabelStatement) {}
};

struct GotoStatement : Statement {
    std::string label;

    GotoStatement() : Statement(AstKind::GotoStatement) {}
};

struct ExpressionStatement : Statement {
    std::unique_ptr<Expression> expression;

    ExpressionStatement() : Statement(AstKind::ExpressionStatement) {}
};

struct IdentifierExpression : Expression {
    std::string name;

    IdentifierExpression() : Expression(AstKind::IdentifierExpression) {}
};

struct LiteralExpression : Expression {
    Token token;

    LiteralExpression() : Expression(AstKind::LiteralExpression) {}
};

struct UnaryExpression : Expression {
    Token op;
    std::unique_ptr<Expression> operand;

    UnaryExpression() : Expression(AstKind::UnaryExpression) {}
};

struct BinaryExpression : Expression {
    Token op;
    std::unique_ptr<Expression> left;
    std::unique_ptr<Expression> right;

    BinaryExpression() : Expression(AstKind::BinaryExpression) {}
};

struct AssignmentExpression : Expression {
    Token op;
    std::unique_ptr<Expression> target;
    std::unique_ptr<Expression> value;

    AssignmentExpression() : Expression(AstKind::AssignmentExpression) {}
};

struct CallArgument {
    std::string name;
    std::unique_ptr<Expression> value;
    SourceRange range{};
};

struct CallExpression : Expression {
    std::unique_ptr<Expression> callee;
    std::vector<CallArgument> arguments;

    CallExpression() : Expression(AstKind::CallExpression) {}
};

struct MemberExpression : Expression {
    std::unique_ptr<Expression> object;
    std::string member;

    MemberExpression() : Expression(AstKind::MemberExpression) {}
};

struct IndexExpression : Expression {
    std::unique_ptr<Expression> object;
    std::unique_ptr<Expression> index;

    IndexExpression() : Expression(AstKind::IndexExpression) {}
};

struct ListExpression : Expression {
    std::vector<std::unique_ptr<Expression>> elements;

    ListExpression() : Expression(AstKind::ListExpression) {}
};

struct MapEntry {
    std::unique_ptr<Expression> key;
    std::unique_ptr<Expression> value;
    SourceRange range{};
};

struct MapExpression : Expression {
    std::vector<MapEntry> entries;

    MapExpression() : Expression(AstKind::MapExpression) {}
};

struct SetExpression : Expression {
    std::vector<std::unique_ptr<Expression>> elements;

    SetExpression() : Expression(AstKind::SetExpression) {}
};

struct VectorExpression : Expression {
    std::vector<std::unique_ptr<Expression>> elements;

    VectorExpression() : Expression(AstKind::VectorExpression) {}
};

struct MatrixExpression : Expression {
    std::vector<std::unique_ptr<Expression>> rows;

    MatrixExpression() : Expression(AstKind::MatrixExpression) {}
};

struct RangeExpression : Expression {
    std::unique_ptr<Expression> start;
    std::unique_ptr<Expression> end;
    std::unique_ptr<Expression> step;
    bool inclusive = false;

    RangeExpression() : Expression(AstKind::RangeExpression) {}
};

struct ParseDiagnostic {
    std::string message;
    SourceRange range{};
};

struct ParseResult {
    Program ast;
    std::vector<TokenizeDiagnostic> tokenize_diagnostics;
    std::vector<ParseDiagnostic> parse_diagnostics;

    bool ok() const {
        return tokenize_diagnostics.empty() && parse_diagnostics.empty();
    }
};

ParseResult parse(std::string_view source);
ParseResult parse_tokens(std::vector<Token> tokens);

} // namespace axiom
