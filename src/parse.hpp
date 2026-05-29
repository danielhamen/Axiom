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
    ExportDeclaration,
    TypeAliasDeclaration,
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
    DoWhileStatement,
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
    ConditionalExpression,
    TypeCheckExpression,
    CastExpression,
    SpreadExpression,
    CallExpression,
    FunctionExpression,
    MemberExpression,
    IndexExpression,
    ListExpression,
    MapExpression,
    SetExpression,
    VectorExpression,
    MatrixExpression,
    RangeExpression,
    DocumentExpression,
    DestructuringDeclaration,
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
    std::vector<TypeRef> union_members;
    bool bracketed = false;
    bool optional = false;
    SourceRange range{};
};

struct Decorator {
    std::string name;
    SourceRange range{};
};

struct DocumentationTag {
    std::string name;
    std::string subject;
    std::string type;
    std::string text;
    SourceRange range{};
};

struct Documentation {
    std::string summary;
    std::string details;
    std::vector<DocumentationTag> tags;
    SourceRange range{};

    bool empty() const {
        return summary.empty() && details.empty() && tags.empty();
    }
};

struct Program : AstNode {
    std::vector<std::unique_ptr<Statement>> declarations;

    Program() : AstNode(AstKind::Program) {}
};

struct UseDeclaration : Statement {
    std::string module;
    bool source_resolved = false;

    UseDeclaration() : Statement(AstKind::UseDeclaration) {}
};

struct ModuleDeclaration : Statement {
    std::string name;
    std::vector<Decorator> decorators;
    Documentation documentation;
    bool exported = false;

    ModuleDeclaration() : Statement(AstKind::ModuleDeclaration) {}
};

struct ExportDeclaration : Statement {
    std::string symbol;

    ExportDeclaration() : Statement(AstKind::ExportDeclaration) {}
};

struct TypeAliasDeclaration : Statement {
    std::string name;
    TypeRef target;
    std::vector<Decorator> decorators;
    Documentation documentation;
    bool exported = false;

    TypeAliasDeclaration() : Statement(AstKind::TypeAliasDeclaration) {}
};

struct NamespaceDeclaration : Statement {
    std::string name;
    std::vector<std::unique_ptr<Statement>> declarations;
    std::vector<Decorator> decorators;
    Documentation documentation;
    bool exported = false;

    NamespaceDeclaration() : Statement(AstKind::NamespaceDeclaration) {}
};

struct VariableDeclaration : Statement {
    bool immutable = false;
    std::string name;
    std::optional<TypeRef> type;
    std::unique_ptr<Expression> initializer;
    std::vector<Decorator> decorators;
    Documentation documentation;
    bool exported = false;

    VariableDeclaration() : Statement(AstKind::VariableDeclaration) {}
};

enum class BindingPatternKind {
    Identifier,
    List,
    Map,
};

struct BindingPattern;

struct BindingPatternEntry {
    std::string key;
    bool rest = false;
    std::unique_ptr<BindingPattern> pattern;
    std::unique_ptr<Expression> default_value;
    SourceRange range{};
};

struct BindingPattern {
    BindingPatternKind kind = BindingPatternKind::Identifier;
    std::string name;
    std::vector<BindingPatternEntry> entries;
    SourceRange range{};
};

struct DestructuringDeclaration : Statement {
    bool immutable = false;
    BindingPattern pattern;
    std::unique_ptr<Expression> initializer;
    std::vector<Decorator> decorators;
    Documentation documentation;
    bool exported = false;

    DestructuringDeclaration() : Statement(AstKind::DestructuringDeclaration) {}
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
    std::vector<Decorator> decorators;
    Documentation documentation;
    bool exported = false;
    bool lowered_body = false;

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
    Documentation documentation;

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
    bool is_exception = false;
    std::optional<TypeRef> parent;
    std::vector<TypeRef> interfaces;
    std::vector<std::unique_ptr<StructField>> fields;
    std::vector<std::unique_ptr<StructMethod>> methods;
    std::vector<Decorator> decorators;
    Documentation documentation;
    bool exported = false;

    StructDeclaration() : Statement(AstKind::StructDeclaration) {}
};

struct InterfaceMethod : AstNode {
    std::string name;
    std::vector<Parameter> parameters;
    std::optional<TypeRef> return_type;
    Documentation documentation;

    InterfaceMethod() : AstNode(AstKind::InterfaceMethod) {}
};

struct InterfaceDeclaration : Statement {
    std::string name;
    std::vector<std::unique_ptr<InterfaceMethod>> methods;
    std::vector<Decorator> decorators;
    Documentation documentation;
    bool exported = false;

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
    std::unique_ptr<BlockStatement> else_branch;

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
    std::unique_ptr<BlockStatement> else_branch;

    WhileStatement() : Statement(AstKind::WhileStatement) {}
};

struct DoWhileStatement : Statement {
    std::unique_ptr<BlockStatement> body;
    std::unique_ptr<Expression> condition;
    std::unique_ptr<BlockStatement> else_branch;

    DoWhileStatement() : Statement(AstKind::DoWhileStatement) {}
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

struct ConditionalExpression : Expression {
    std::unique_ptr<Expression> condition;
    std::unique_ptr<Expression> then_branch;
    std::unique_ptr<Expression> else_branch;

    ConditionalExpression() : Expression(AstKind::ConditionalExpression) {}
};

struct TypeCheckExpression : Expression {
    std::unique_ptr<Expression> value;
    TypeRef target_type;

    TypeCheckExpression() : Expression(AstKind::TypeCheckExpression) {}
};

struct CastExpression : Expression {
    std::unique_ptr<Expression> value;
    TypeRef target_type;

    CastExpression() : Expression(AstKind::CastExpression) {}
};

struct SpreadExpression : Expression {
    std::unique_ptr<Expression> value;

    SpreadExpression() : Expression(AstKind::SpreadExpression) {}
};

struct CallArgument {
    std::string name;
    std::unique_ptr<Expression> value;
    SourceRange range{};
};

struct CallExpression : Expression {
    std::unique_ptr<Expression> callee;
    std::vector<CallArgument> arguments;
    bool implicit = false;

    CallExpression() : Expression(AstKind::CallExpression) {}
};

struct FunctionExpression : Expression {
    std::vector<Parameter> parameters;
    std::unique_ptr<BlockStatement> body;
    std::string generated_name;

    FunctionExpression() : Expression(AstKind::FunctionExpression) {}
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
    std::string generator_binding;
    std::unique_ptr<Expression> generator_iterable;
    std::unique_ptr<Expression> generator_filter;

    ListExpression() : Expression(AstKind::ListExpression) {}
};

struct MapEntry {
    std::unique_ptr<Expression> key;
    std::unique_ptr<Expression> value;
    SourceRange range{};
};

struct MapExpression : Expression {
    std::vector<MapEntry> entries;
    std::string generator_binding;
    std::unique_ptr<Expression> generator_iterable;
    std::unique_ptr<Expression> generator_filter;

    MapExpression() : Expression(AstKind::MapExpression) {}
};

struct SetExpression : Expression {
    std::vector<std::unique_ptr<Expression>> elements;
    std::string generator_binding;
    std::unique_ptr<Expression> generator_iterable;
    std::unique_ptr<Expression> generator_filter;

    SetExpression() : Expression(AstKind::SetExpression) {}
};

struct VectorExpression : Expression {
    std::vector<std::unique_ptr<Expression>> elements;
    std::string generator_binding;
    std::unique_ptr<Expression> generator_iterable;
    std::unique_ptr<Expression> generator_filter;

    VectorExpression() : Expression(AstKind::VectorExpression) {}
};

struct MatrixExpression : Expression {
    std::vector<std::unique_ptr<Expression>> rows;
    std::string generator_binding;
    std::unique_ptr<Expression> generator_iterable;
    std::unique_ptr<Expression> generator_filter;

    MatrixExpression() : Expression(AstKind::MatrixExpression) {}
};

struct RangeExpression : Expression {
    std::unique_ptr<Expression> start;
    std::unique_ptr<Expression> end;
    std::unique_ptr<Expression> step;
    bool inclusive = false;

    RangeExpression() : Expression(AstKind::RangeExpression) {}
};

struct DocumentTemplateSegment {
    std::string text;
    std::unique_ptr<Expression> expression;
    SourceRange range{};
};

struct DocumentExpression : Expression {
    std::string format;
    std::vector<DocumentTemplateSegment> segments;
    std::unique_ptr<Expression> value;

    DocumentExpression() : Expression(AstKind::DocumentExpression) {}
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
