#include "bytecode_emitter.hpp"

#include "bytecode_ops.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <sstream>
#include <unordered_map>

namespace axiom {

namespace {

struct Binding {
    std::size_t slot = 0;
    Type type = Type::unknown();
    bool immutable = false;
};

struct FunctionContext {
    IrFunction function;
    std::size_t next_slot = 0;
    std::size_t next_label = 0;
    std::vector<std::unordered_map<std::string, Binding>> scopes{{}};
    std::unordered_map<std::string, std::size_t> struct_def_slots;
    std::unordered_map<std::string, std::size_t> interface_def_slots;
    std::unordered_map<std::string, std::size_t> namespace_slots;
    std::vector<std::pair<std::string, std::string>> loop_labels;
};

std::string slot(std::size_t index) {
    return "$" + std::to_string(index);
}

std::string integer_immediate(std::int64_t value) {
    return "#" + std::to_string(value);
}

std::string escape_string(const std::string& value) {
    std::string out;
    for (char ch : value) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += ch; break;
        }
    }
    return out;
}

std::string string_immediate(const std::string& value) {
    return "#~\"" + escape_string(value) + "\"";
}

std::string upper_ascii(std::string value) {
    std::ranges::transform(value, value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::toupper(ch));
    });
    return value;
}

std::string emitted_qualified_name(std::string name) {
    for (char& ch : name) {
        if (ch == '.') {
            ch = '_';
        }
    }
    return name == "main" ? "axiom_user_main" : name;
}

std::string first_path_segment(const std::string& name) {
    const std::size_t dot = name.find('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

std::string path_after_first_segment(const std::string& name) {
    const std::size_t dot = name.find('.');
    return dot == std::string::npos ? "" : name.substr(dot + 1);
}

std::string visibility_name(Visibility visibility) {
    switch (visibility) {
        case Visibility::Private: return "private";
        case Visibility::Protected: return "protected";
        case Visibility::Public: return "public";
    }
    return "public";
}

const RangeExpression* range_iterable(const Expression* expr) {
    if (auto* range = dynamic_cast<const RangeExpression*>(expr)) {
        return range;
    }
    if (auto* list = dynamic_cast<const ListExpression*>(expr);
        list != nullptr && list->elements.size() == 1) {
        return dynamic_cast<const RangeExpression*>(list->elements.front().get());
    }
    return nullptr;
}

const LiteralExpression* string_literal(const Expression* expr) {
    auto* literal = dynamic_cast<const LiteralExpression*>(expr);
    if (literal != nullptr && literal->token.kind == TokenKind::String) {
        return literal;
    }
    return nullptr;
}

class BytecodeEmitter {
public:
    BytecodeEmitter(const Program& program, const SemanticResult& semantics)
        : program_(program), semantics_(semantics) {
        result_.module.module_name = semantics.module_name;
        result_.module.imports = semantics.imports;
        result_.module.module_imports = semantics.module_imports;
        collect_declarations();
    }

    EmitResult emit() {
        emit_entry_function();
        for (const auto& declaration : program_.declarations) {
            if (auto* fn = dynamic_cast<FunctionDeclaration*>(declaration.get())) {
                emit_function(*fn);
            } else if (auto* st = dynamic_cast<StructDeclaration*>(declaration.get())) {
                for (const auto& method : st->methods) {
                    if (method->function) {
                        emit_function(*method->function,
                                      st->name + "_" + method->function->name,
                                      method->is_static ? "" : st->name);
                    }
                }
            } else if (auto* ns = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                emit_namespace_functions(*ns, "");
            }
        }
        result_.bytecode = render_ir_module(result_.module);
        return std::move(result_);
    }

private:
    void diagnostic(const AstNode& node, std::string message) {
        EmitDiagnostic diag;
        diag.message = std::move(message);
        diag.range = node.range;
        result_.diagnostics.push_back(std::move(diag));
    }

    void collect_declarations() {
        for (const auto& declaration : program_.declarations) {
            if (auto* st = dynamic_cast<StructDeclaration*>(declaration.get())) {
                structs_[st->name] = st;
            } else if (auto* iface = dynamic_cast<InterfaceDeclaration*>(declaration.get())) {
                interfaces_[iface->name] = iface;
            } else if (auto* ns = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                namespaces_[ns->name] = ns;
            }
        }
    }

    void emit_namespace_functions(const NamespaceDeclaration& ns, const std::string& prefix) {
        const std::string ns_name = prefix.empty() ? ns.name : prefix + "." + ns.name;
        for (const auto& declaration : ns.declarations) {
            if (auto* fn = dynamic_cast<FunctionDeclaration*>(declaration.get())) {
                emit_function(*fn, emitted_qualified_name(ns_name + "." + fn->name));
            } else if (auto* nested = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                emit_namespace_functions(*nested, ns_name);
            }
        }
    }

    void add_import_for_opcode(const std::string& opcode) {
        if (const BytecodeOpInfo* op = find_bytecode_operation(opcode)) {
            result_.module.imports.insert(std::string(op->category));
        }
    }

    void emit_op(FunctionContext& ctx, std::string opcode, std::vector<std::string> operands = {}) {
        add_import_for_opcode(opcode);
        IrInstruction ins;
        ins.opcode = std::move(opcode);
        ins.operands = std::move(operands);
        ctx.function.instructions.push_back(std::move(ins));
    }

    void emit_label(FunctionContext& ctx, const std::string& label) {
        IrInstruction ins;
        ins.label = label;
        ctx.function.instructions.push_back(std::move(ins));
    }

    std::string make_label(FunctionContext& ctx, std::string prefix) {
        return "L_" + std::move(prefix) + "_" + std::to_string(ctx.next_label++);
    }

    std::size_t allocate_slot(FunctionContext& ctx) {
        return ctx.next_slot++;
    }

    std::size_t temp_slot(FunctionContext& ctx) {
        return allocate_slot(ctx);
    }

    void push_scope(FunctionContext& ctx) {
        ctx.scopes.emplace_back();
    }

    void pop_scope(FunctionContext& ctx) {
        if (ctx.scopes.size() > 1) {
            ctx.scopes.pop_back();
        }
    }

    bool declare(FunctionContext& ctx, const std::string& name, Binding binding) {
        return ctx.scopes.back().emplace(name, std::move(binding)).second;
    }

    Binding* resolve(FunctionContext& ctx, const std::string& name) {
        for (auto it = ctx.scopes.rbegin(); it != ctx.scopes.rend(); ++it) {
            auto binding = it->find(name);
            if (binding != it->end()) {
                return &binding->second;
            }
        }
        return nullptr;
    }

    Type expression_type(FunctionContext& ctx, const Expression* expr) {
        if (auto* ident = dynamic_cast<const IdentifierExpression*>(expr)) {
            if (Binding* binding = resolve(ctx, ident->name)) {
                return binding->type;
            }
        }
        if (auto* literal = dynamic_cast<const LiteralExpression*>(expr)) {
            switch (literal->token.kind) {
                case TokenKind::Integer: return Type::primitive(TypeKind::Integer);
                case TokenKind::Float: return Type::primitive(TypeKind::Float);
                case TokenKind::String: return Type::primitive(TypeKind::String);
                case TokenKind::KeywordTrue:
                case TokenKind::KeywordFalse:
                    return Type::primitive(TypeKind::Boolean);
                case TokenKind::KeywordNull:
                    return Type::primitive(TypeKind::Null);
                default:
                    break;
            }
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(expr)) {
            Type object = expression_type(ctx, member->object.get());
            if (object.kind == TypeKind::Struct) {
                const Symbol* st = semantics_.symbols.resolve_global(object.name);
                if (st != nullptr) {
                    for (const StructFieldSymbol& field : st->fields) {
                        if (field.name == member->member) {
                            return field.type;
                        }
                    }
                }
            }
        }
        if (dynamic_cast<const MapExpression*>(expr)) return Type::map();
        if (dynamic_cast<const SetExpression*>(expr)) return Type::set();
        if (dynamic_cast<const VectorExpression*>(expr)) return Type::vector();
        if (dynamic_cast<const MatrixExpression*>(expr)) return Type::matrix();
        if (dynamic_cast<const ListExpression*>(expr)) return Type::list();
        return Type::any();
    }

    bool is_string_expression(FunctionContext& ctx, const Expression* expr) {
        return expression_type(ctx, expr).kind == TypeKind::String;
    }

    void emit_type_hint(FunctionContext& ctx, std::size_t target_slot, const Type& type) {
        if (type.kind == TypeKind::Unknown || type.kind == TypeKind::Any || type.kind == TypeKind::Void) {
            return;
        }
        emit_op(ctx, "TYPE_HINT", {slot(target_slot), string_immediate(type_to_bytecode_name(type))});
    }

    void emit_entry_function() {
        FunctionContext ctx;
        ctx.function.name = "main";
        ctx.function.entry = true;
        for (const auto& declaration : program_.declarations) {
            if (auto* ns = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                ensure_namespace(ctx, ns->name);
            }
        }
        for (const auto& declaration : program_.declarations) {
            if (dynamic_cast<FunctionDeclaration*>(declaration.get()) ||
                dynamic_cast<StructDeclaration*>(declaration.get()) ||
                dynamic_cast<InterfaceDeclaration*>(declaration.get()) ||
                dynamic_cast<NamespaceDeclaration*>(declaration.get()) ||
                dynamic_cast<UseDeclaration*>(declaration.get()) ||
                dynamic_cast<ModuleDeclaration*>(declaration.get())) {
                continue;
            }
            emit_statement(ctx, *declaration);
        }
        emit_op(ctx, "HALT");
        result_.module.functions.push_back(std::move(ctx.function));
    }

    void emit_function(const FunctionDeclaration& fn,
                       const std::string& forced_name = "",
                       const std::string& self_type = "") {
        FunctionContext ctx;
        const Symbol* fn_symbol = forced_name.empty() ? next_emitted_function_symbol(fn.name)
                                                      : semantics_.symbols.resolve_global(fn.name);
        ctx.function.name = !forced_name.empty() ? forced_name :
                            (fn_symbol == nullptr ? mangle_function_name(fn.name) : fn_symbol->emitted_name);
        ctx.function.entry = false;

        std::size_t arg_index = 0;
        if (!self_type.empty()) {
            std::size_t self_slot = allocate_slot(ctx);
            declare(ctx, "self", Binding{self_slot, Type::struct_type(self_type), true});
            emit_op(ctx, "SELF", {slot(self_slot)});
            emit_type_hint(ctx, self_slot, Type::struct_type(self_type));
            emit_op(ctx, "IMM", {slot(self_slot)});
            arg_index = 1;
        }

        for (std::size_t i = 0; i < fn.parameters.size(); i++) {
            const Parameter& parameter = fn.parameters[i];
            Type type = parameter.type ? type_from_ref(*parameter.type) : Type::any();
            std::size_t param_slot = allocate_slot(ctx);
            declare(ctx, parameter.name, Binding{param_slot, type, true});
            if (parameter.keyword_only) {
                if (parameter.default_value) {
                    emit_op(ctx, "KWARG_GET_DEFAULT", {
                        slot(param_slot),
                        string_immediate(parameter.name),
                        emit_expression(ctx, *parameter.default_value),
                    });
                } else {
                    emit_op(ctx, "KWARG_REQUIRE", {
                        string_immediate(parameter.name),
                        string_immediate(type_to_bytecode_name(type)),
                    });
                    emit_op(ctx, "KWARG_GET", {slot(param_slot), string_immediate(parameter.name)});
                }
            } else {
                if (parameter.default_value) {
                    emit_op(ctx, "ARG_GET_DEFAULT", {
                        slot(param_slot),
                        integer_immediate(static_cast<std::int64_t>(arg_index)),
                        emit_expression(ctx, *parameter.default_value),
                    });
                } else {
                    emit_op(ctx, "ARG_REQUIRE", {
                        integer_immediate(static_cast<std::int64_t>(arg_index)),
                        string_immediate(type_to_bytecode_name(type)),
                    });
                    emit_op(ctx, "ARG_GET", {slot(param_slot), integer_immediate(static_cast<std::int64_t>(arg_index))});
                }
                arg_index++;
            }
            emit_type_hint(ctx, param_slot, type);
            emit_op(ctx, "IMM", {slot(param_slot)});
        }

        if (fn.body) {
            for (const auto& statement : fn.body->statements) {
                emit_statement(ctx, *statement);
            }
        }
        emit_op(ctx, "RET");
        result_.module.functions.push_back(std::move(ctx.function));
    }

    const Symbol* next_emitted_function_symbol(const std::string& name) {
        auto overload_it = semantics_.function_overloads.find(name);
        if (overload_it == semantics_.function_overloads.end() || overload_it->second.empty()) {
            return semantics_.symbols.resolve_global(name);
        }
        std::size_t& index = emitted_function_counts_[name];
        if (index >= overload_it->second.size()) {
            return &overload_it->second.back();
        }
        return &overload_it->second[index++];
    }

    void emit_statement(FunctionContext& ctx, const Statement& statement) {
        if (auto* var = dynamic_cast<const VariableDeclaration*>(&statement)) {
            emit_variable(ctx, *var);
        } else if (auto* block = dynamic_cast<const BlockStatement*>(&statement)) {
            emit_block(ctx, *block);
        } else if (auto* ret = dynamic_cast<const ReturnStatement*>(&statement)) {
            if (ret->value) {
                emit_op(ctx, "RET", {emit_expression(ctx, *ret->value)});
            } else {
                emit_op(ctx, "RET");
            }
        } else if (auto* for_in = dynamic_cast<const ForInStatement*>(&statement)) {
            emit_for_in(ctx, *for_in);
        } else if (auto* if_stmt = dynamic_cast<const IfStatement*>(&statement)) {
            emit_if(ctx, *if_stmt);
        } else if (auto* while_stmt = dynamic_cast<const WhileStatement*>(&statement)) {
            emit_while(ctx, *while_stmt);
        } else if (dynamic_cast<const BreakStatement*>(&statement)) {
            if (!ctx.loop_labels.empty()) {
                emit_op(ctx, "JMP", {ctx.loop_labels.back().second});
            }
        } else if (dynamic_cast<const ContinueStatement*>(&statement)) {
            if (!ctx.loop_labels.empty()) {
                emit_op(ctx, "JMP", {ctx.loop_labels.back().first});
            }
        } else if (auto* throw_stmt = dynamic_cast<const ThrowStatement*>(&statement)) {
            emit_op(ctx, "THROW", {throw_stmt->value ? emit_expression(ctx, *throw_stmt->value) : "#null"});
        } else if (auto* try_stmt = dynamic_cast<const TryStatement*>(&statement)) {
            emit_try(ctx, *try_stmt);
        } else if (auto* label = dynamic_cast<const LabelStatement*>(&statement)) {
            emit_label(ctx, label->name);
        } else if (auto* go = dynamic_cast<const GotoStatement*>(&statement)) {
            emit_op(ctx, "JMP", {go->label});
        } else if (auto* ns = dynamic_cast<const NamespaceDeclaration*>(&statement)) {
            ensure_namespace(ctx, ns->name);
        } else if (auto* expr = dynamic_cast<const ExpressionStatement*>(&statement)) {
            if (expr->expression) {
                emit_expression(ctx, *expr->expression);
            }
        }
    }

    void emit_block(FunctionContext& ctx, const BlockStatement& block) {
        push_scope(ctx);
        for (const auto& statement : block.statements) {
            emit_statement(ctx, *statement);
        }
        pop_scope(ctx);
    }

    void emit_variable(FunctionContext& ctx, const VariableDeclaration& var) {
        Type declared = var.type ? type_from_ref(*var.type) : Type::any();
        std::size_t var_slot = allocate_slot(ctx);
        declare(ctx, var.name, Binding{var_slot, declared, var.immutable});
        std::string value = var.initializer ? emit_expression(ctx, *var.initializer) : "#null";
        emit_op(ctx, "STORE", {slot(var_slot), value});
        emit_type_hint(ctx, var_slot, declared);
        if (var.immutable) {
            emit_op(ctx, "IMM", {slot(var_slot)});
        }
    }

    void emit_if(FunctionContext& ctx, const IfStatement& stmt) {
        const std::string else_label = make_label(ctx, "else");
        const std::string end_label = make_label(ctx, "endif");
        std::string condition = stmt.condition ? emit_expression(ctx, *stmt.condition) : "#false";
        emit_op(ctx, "JMP_IF_NOT", {else_label, condition});
        if (stmt.then_branch) {
            emit_block(ctx, *stmt.then_branch);
        }
        emit_op(ctx, "JMP", {end_label});
        emit_label(ctx, else_label);
        if (stmt.else_branch) {
            emit_block(ctx, *stmt.else_branch);
        }
        emit_label(ctx, end_label);
    }

    void emit_while(FunctionContext& ctx, const WhileStatement& stmt) {
        const std::string loop_label = make_label(ctx, "while");
        const std::string end_label = make_label(ctx, "endwhile");
        emit_label(ctx, loop_label);
        std::string condition = stmt.condition ? emit_expression(ctx, *stmt.condition) : "#false";
        emit_op(ctx, "JMP_IF_NOT", {end_label, condition});
        ctx.loop_labels.push_back({loop_label, end_label});
        if (stmt.body) {
            emit_block(ctx, *stmt.body);
        }
        ctx.loop_labels.pop_back();
        emit_op(ctx, "JMP", {loop_label});
        emit_label(ctx, end_label);
    }

    void emit_try(FunctionContext& ctx, const TryStatement& stmt) {
        const std::string catch_label = make_label(ctx, "catch");
        const std::string finally_label = make_label(ctx, "finally");
        const std::string end_label = make_label(ctx, "endtry");
        emit_op(ctx, "TRY", {stmt.catch_body ? catch_label : finally_label});
        if (stmt.body) {
            emit_block(ctx, *stmt.body);
        }
        emit_op(ctx, "END_TRY");
        if (stmt.finally_body) {
            emit_block(ctx, *stmt.finally_body);
        }
        emit_op(ctx, "JMP", {end_label});
        if (stmt.catch_body) {
            emit_label(ctx, catch_label);
            emit_op(ctx, "CATCH");
            push_scope(ctx);
            if (!stmt.catch_binding.empty()) {
                std::size_t error_slot = allocate_slot(ctx);
                declare(ctx, stmt.catch_binding, Binding{error_slot, Type::error(), false});
                emit_op(ctx, "ERR_GET", {slot(error_slot)});
            }
            for (const auto& statement : stmt.catch_body->statements) {
                emit_statement(ctx, *statement);
            }
            pop_scope(ctx);
            emit_op(ctx, "ERR_CLEAR");
        }
        if (!stmt.catch_body && stmt.finally_body) {
            emit_label(ctx, finally_label);
            emit_block(ctx, *stmt.finally_body);
            emit_op(ctx, "THROW", {"#null"});
        } else if (stmt.finally_body) {
            emit_block(ctx, *stmt.finally_body);
        }
        emit_label(ctx, end_label);
    }

    void emit_for_in(FunctionContext& ctx, const ForInStatement& stmt) {
        push_scope(ctx);
        std::size_t binding_slot = allocate_slot(ctx);
        declare(ctx, stmt.binding, Binding{binding_slot, Type::any(), false});

        std::string iterable;
        if (const RangeExpression* range = range_iterable(stmt.iterable.get())) {
            iterable = emit_range_list(ctx, *range);
        } else {
            iterable = stmt.iterable ? emit_expression(ctx, *stmt.iterable) : "#null";
        }
        std::size_t index_slot = temp_slot(ctx);
        std::size_t len_slot = temp_slot(ctx);
        emit_op(ctx, "STORE", {slot(index_slot), "#0"});
        emit_op(ctx, "LIST_LEN", {slot(len_slot), iterable});
        const std::string loop_label = make_label(ctx, "for_list");
        const std::string continue_label = make_label(ctx, "continue_for_list");
        const std::string end_label = make_label(ctx, "end_for_list");
        emit_label(ctx, loop_label);
        emit_op(ctx, "JMP_GTE", {end_label, slot(index_slot), slot(len_slot)});
        emit_op(ctx, "LIST_GET", {slot(binding_slot), iterable, slot(index_slot)});
        ctx.loop_labels.push_back({continue_label, end_label});
        if (stmt.body) {
            emit_block(ctx, *stmt.body);
        }
        ctx.loop_labels.pop_back();
        emit_label(ctx, continue_label);
        emit_op(ctx, "INC", {slot(index_slot), slot(index_slot)});
        emit_op(ctx, "JMP", {loop_label});
        emit_label(ctx, end_label);
        pop_scope(ctx);
    }

    std::string emit_expression(FunctionContext& ctx, const Expression& expr) {
        if (auto* ident = dynamic_cast<const IdentifierExpression*>(&expr)) {
            if (Binding* binding = resolve(ctx, ident->name)) {
                return slot(binding->slot);
            }
            if (const Symbol* symbol = semantics_.symbols.resolve_global(ident->name);
                symbol != nullptr && symbol->kind == SymbolKind::Namespace) {
                return slot(ensure_namespace(ctx, ident->name));
            }
            diagnostic(*ident, "Unknown identifier during emission: " + ident->name);
            return "#null";
        }
        if (auto* lit = dynamic_cast<const LiteralExpression*>(&expr)) {
            return emit_literal(*lit);
        }
        if (auto* unary = dynamic_cast<const UnaryExpression*>(&expr)) {
            return emit_unary(ctx, *unary);
        }
        if (auto* binary = dynamic_cast<const BinaryExpression*>(&expr)) {
            return emit_binary(ctx, *binary);
        }
        if (auto* assignment = dynamic_cast<const AssignmentExpression*>(&expr)) {
            return emit_assignment(ctx, *assignment);
        }
        if (auto* call = dynamic_cast<const CallExpression*>(&expr)) {
            return emit_call(ctx, *call);
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(&expr)) {
            return emit_member(ctx, *member);
        }
        if (auto* index = dynamic_cast<const IndexExpression*>(&expr)) {
            return emit_index(ctx, *index);
        }
        if (auto* list = dynamic_cast<const ListExpression*>(&expr)) {
            return emit_list(ctx, *list);
        }
        if (auto* map = dynamic_cast<const MapExpression*>(&expr)) {
            return emit_map(ctx, *map);
        }
        if (auto* set = dynamic_cast<const SetExpression*>(&expr)) {
            return emit_set(ctx, *set);
        }
        if (auto* vec = dynamic_cast<const VectorExpression*>(&expr)) {
            return emit_vector(ctx, *vec);
        }
        if (auto* mat = dynamic_cast<const MatrixExpression*>(&expr)) {
            return emit_matrix(ctx, *mat);
        }
        if (auto* range = dynamic_cast<const RangeExpression*>(&expr)) {
            return emit_range_list(ctx, *range);
        }
        return "#null";
    }

    std::string emit_literal(const LiteralExpression& literal) const {
        switch (literal.token.kind) {
            case TokenKind::Integer:
            case TokenKind::Float:
                return "#" + literal.token.lexeme;
            case TokenKind::String:
                return string_immediate(literal.token.lexeme);
            case TokenKind::KeywordTrue:
                return "#true";
            case TokenKind::KeywordFalse:
                return "#false";
            case TokenKind::KeywordNull:
                return "#null";
            default:
                return "#null";
        }
    }

    std::string emit_unary(FunctionContext& ctx, const UnaryExpression& unary) {
        std::string value = unary.operand ? emit_expression(ctx, *unary.operand) : "#null";
        if (unary.op.kind == TokenKind::Plus) {
            return value;
        }
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, unary.op.kind == TokenKind::Bang ? "NOT" : "NEG", {slot(out), value});
        return slot(out);
    }

    std::string emit_binary(FunctionContext& ctx, const BinaryExpression& binary) {
        std::string lhs = binary.left ? emit_expression(ctx, *binary.left) : "#null";
        std::string rhs = binary.right ? emit_expression(ctx, *binary.right) : "#null";
        std::string opcode;
        switch (binary.op.kind) {
            case TokenKind::Plus:
                opcode = (is_string_expression(ctx, binary.left.get()) ||
                          is_string_expression(ctx, binary.right.get())) ? "STR_CONCAT" : "ADD";
                break;
            case TokenKind::Minus: opcode = "SUB"; break;
            case TokenKind::Star: opcode = "MUL"; break;
            case TokenKind::Slash: opcode = "DIV"; break;
            case TokenKind::Percent: opcode = "MOD"; break;
            case TokenKind::EqualEqual: opcode = "EQ"; break;
            case TokenKind::BangEqual: opcode = "NEQ"; break;
            case TokenKind::LeftAngle: opcode = "LT"; break;
            case TokenKind::LessEqual: opcode = "LTE"; break;
            case TokenKind::RightAngle: opcode = "GT"; break;
            case TokenKind::GreaterEqual: opcode = "GTE"; break;
            case TokenKind::AndAnd: opcode = "AND"; break;
            case TokenKind::OrOr: opcode = "OR"; break;
            default: opcode = "ADD"; break;
        }
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, opcode, {slot(out), lhs, rhs});
        return slot(out);
    }

    std::string emit_assignment(FunctionContext& ctx, const AssignmentExpression& assignment) {
        std::string value = assignment.value ? emit_expression(ctx, *assignment.value) : "#null";
        if (auto* target = dynamic_cast<IdentifierExpression*>(assignment.target.get())) {
            Binding* binding = resolve(ctx, target->name);
            if (binding == nullptr) {
                diagnostic(*target, "Unknown assignment target: " + target->name);
                return value;
            }
            if (assignment.op.kind != TokenKind::Equal) {
                value = emit_compound_assignment_value(ctx, assignment.op.kind, slot(binding->slot), value);
            }
            emit_op(ctx, "STORE", {slot(binding->slot), value});
            return slot(binding->slot);
        }
        if (auto* member = dynamic_cast<MemberExpression*>(assignment.target.get())) {
            std::string object = member->object ? emit_expression(ctx, *member->object) : "#null";
            if (assignment.op.kind != TokenKind::Equal) {
                std::size_t current = temp_slot(ctx);
                emit_op(ctx, "STRUCT_GET", {slot(current), object, string_immediate(member->member)});
                value = emit_compound_assignment_value(ctx, assignment.op.kind, slot(current), value);
            }
            emit_op(ctx, "STRUCT_SET", {object, string_immediate(member->member), value});
            return object;
        }
        if (auto* index = dynamic_cast<IndexExpression*>(assignment.target.get())) {
            std::string object = index->object ? emit_expression(ctx, *index->object) : "#null";
            std::string key = index->index ? emit_expression(ctx, *index->index) : "#0";
            Type object_type = expression_type(ctx, index->object.get());
            if (assignment.op.kind != TokenKind::Equal) {
                std::size_t current = temp_slot(ctx);
                const std::string get_op = object_type.kind == TypeKind::Map ? "MAP_GET" :
                                           (object_type.kind == TypeKind::Vector ? "VEC_GET" : "LIST_GET");
                emit_op(ctx, get_op, {slot(current), object, key});
                value = emit_compound_assignment_value(ctx, assignment.op.kind, slot(current), value);
            }
            const std::string set_op = object_type.kind == TypeKind::Map ? "MAP_SET" :
                                       (object_type.kind == TypeKind::Vector ? "VEC_SET" : "LIST_SET");
            emit_op(ctx, set_op, {object, key, value});
            return object;
        }
        diagnostic(assignment, "Unsupported assignment target");
        return value;
    }

    std::string emit_compound_assignment_value(FunctionContext& ctx,
                                               TokenKind op,
                                               const std::string& lhs,
                                               const std::string& rhs) {
        std::size_t out = temp_slot(ctx);
        std::string opcode = "ADD";
        if (op == TokenKind::MinusEqual) opcode = "SUB";
        else if (op == TokenKind::StarEqual) opcode = "MUL";
        else if (op == TokenKind::SlashEqual) opcode = "DIV";
        else if (op == TokenKind::PercentEqual) opcode = "MOD";
        emit_op(ctx, opcode, {slot(out), lhs, rhs});
        return slot(out);
    }

    std::string emit_member(FunctionContext& ctx, const MemberExpression& member) {
        const std::string name = dotted_name(&member);
        if (const Symbol* symbol = semantics_.symbols.resolve_global(name);
            symbol != nullptr && symbol->kind == SymbolKind::Variable) {
            const std::string root = first_path_segment(name);
            const std::string path = path_after_first_segment(name);
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, "NAMESPACE_GET", {
                slot(out),
                slot(ensure_namespace(ctx, root)),
                string_immediate(path),
            });
            return slot(out);
        }
        std::string object = member.object ? emit_expression(ctx, *member.object) : "#null";
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "STRUCT_GET", {slot(out), object, string_immediate(member.member)});
        return slot(out);
    }

    std::string emit_index(FunctionContext& ctx, const IndexExpression& index) {
        std::string object = index.object ? emit_expression(ctx, *index.object) : "#null";
        std::string key = index.index ? emit_expression(ctx, *index.index) : "#0";
        Type object_type = expression_type(ctx, index.object.get());
        std::size_t out = temp_slot(ctx);
        const std::string opcode = object_type.kind == TypeKind::Map ? "MAP_GET" :
                                   (object_type.kind == TypeKind::Vector ? "VEC_GET" : "LIST_GET");
        emit_op(ctx, opcode, {slot(out), object, key});
        return slot(out);
    }

    std::string emit_call(FunctionContext& ctx, const CallExpression& call) {
        const std::string callee = dotted_name(call.callee.get());
        if (callee == "System.out.print" || callee == "System.out.printLn") {
            std::string arg = call.arguments.empty() ? "#null" : emit_call_argument_value(ctx, call.arguments.front());
            emit_op(ctx, callee.ends_with("printLn") ? "PRINTLN" : "PRINT", {arg});
            return "#null";
        }
        if (std::optional<std::string> io = emit_io_call(ctx, call, callee)) {
            return *io;
        }
        if (callee == "bytecode" || callee == "bytecodeVoid") {
            return emit_bytecode_intrinsic(ctx, call, callee == "bytecodeVoid");
        }
        if (std::optional<std::string> static_call = emit_struct_static_call(ctx, call, callee)) {
            return *static_call;
        }
        if (std::optional<std::string> namespace_call = emit_namespace_call(ctx, call, callee)) {
            return *namespace_call;
        }
        if (auto* member = dynamic_cast<MemberExpression*>(call.callee.get())) {
            if (semantics_.symbols.resolve_global(callee) == nullptr) {
                std::string object = member->object ? emit_expression(ctx, *member->object) : "#null";
                emit_pending_call_arguments(ctx, call);
                std::size_t out = temp_slot(ctx);
                emit_op(ctx, "STRUCT_CALL", {slot(out), object, string_immediate(member->member)});
                return slot(out);
            }
        }
        if (const Symbol* symbol = resolve_call_symbol(callee, call)) {
            if (symbol->kind == SymbolKind::Struct) {
                return emit_struct_constructor(ctx, *symbol, call);
            }
            if (symbol->kind == SymbolKind::Function) {
                emit_pending_call_arguments(ctx, call);
                emit_op(ctx, "CALL", {symbol->emitted_name});
                std::size_t out = temp_slot(ctx);
                emit_op(ctx, "POP", {slot(out)});
                return slot(out);
            }
        }
        if (const BytecodeOpInfo* op_info = find_bytecode_callable(callee)) {
            return emit_bytecode_operation_call(ctx, call, *op_info);
        }
        diagnostic(call, "Unknown callable during emission: " + callee);
        return "#null";
    }

    std::string emit_call_argument_value(FunctionContext& ctx, const CallArgument& argument) {
        return argument.value ? emit_expression(ctx, *argument.value) : "#null";
    }

    void emit_pending_call_arguments(FunctionContext& ctx, const CallExpression& call) {
        for (const CallArgument& arg : call.arguments) {
            if (arg.name.empty()) {
                emit_op(ctx, "ARG", {emit_call_argument_value(ctx, arg)});
            } else {
                emit_op(ctx, "KWARG", {string_immediate(arg.name), emit_call_argument_value(ctx, arg)});
            }
        }
    }

    const Symbol* resolve_call_symbol(const std::string& callee, const CallExpression& call) const {
        auto overload_it = semantics_.function_overloads.find(callee);
        if (overload_it == semantics_.function_overloads.end()) {
            return semantics_.symbols.resolve_global(callee);
        }
        const Symbol* best = nullptr;
        int best_score = 1000000;
        for (const Symbol& overload : overload_it->second) {
            if (auto score = call_match_score(overload, call); score.has_value() && *score < best_score) {
                best = &overload;
                best_score = *score;
            }
        }
        if (best != nullptr) {
            return best;
        }
        return overload_it->second.empty() ? nullptr : &overload_it->second.front();
    }

    std::optional<int> call_match_score(const Symbol& symbol, const CallExpression& call) const {
        std::size_t positional_count = 0;
        std::vector<std::string> keywords;
        for (const CallArgument& arg : call.arguments) {
            if (arg.name.empty()) {
                positional_count++;
            } else {
                keywords.push_back(arg.name);
            }
        }
        std::size_t positional_seen = 0;
        int score = 0;
        for (const ParameterSymbol& parameter : symbol.parameters) {
            if (parameter.name == "self") {
                continue;
            }
            bool keyword_supplied = std::find(keywords.begin(), keywords.end(), parameter.name) != keywords.end();
            if (parameter.keyword_only) {
                if (!keyword_supplied && !parameter.has_default) {
                    return std::nullopt;
                }
                if (!keyword_supplied && parameter.has_default) {
                    score += 10;
                } else if (keyword_supplied && parameter.has_default) {
                    score += 1;
                }
                continue;
            }
            if (positional_seen < positional_count) {
                positional_seen++;
                if (parameter.has_default) {
                    score += 1;
                }
            } else if (!keyword_supplied && !parameter.has_default) {
                return std::nullopt;
            } else if (!keyword_supplied && parameter.has_default) {
                score += 10;
            } else if (keyword_supplied && parameter.has_default) {
                score += 1;
            }
        }
        if (positional_seen < positional_count) {
            return std::nullopt;
        }
        for (const std::string& keyword : keywords) {
            bool found = false;
            for (const ParameterSymbol& parameter : symbol.parameters) {
                if (parameter.name == keyword && parameter.name != "self") {
                    found = true;
                    break;
                }
            }
            if (!found) {
                return std::nullopt;
            }
        }
        return score;
    }

    std::optional<std::string> emit_struct_static_call(FunctionContext& ctx,
                                                       const CallExpression& call,
                                                       const std::string& callee) {
        auto* member = dynamic_cast<MemberExpression*>(call.callee.get());
        if (member == nullptr) {
            return std::nullopt;
        }
        const std::string owner = dotted_name(member->object.get());
        const Symbol* owner_symbol = semantics_.symbols.resolve_global(owner);
        const Symbol* method_symbol = semantics_.symbols.resolve_global(callee);
        if (owner_symbol == nullptr || owner_symbol->kind != SymbolKind::Struct ||
            method_symbol == nullptr || method_symbol->kind != SymbolKind::Function ||
            !method_symbol->static_method) {
            return std::nullopt;
        }
        const std::size_t def_slot = ensure_struct_def(ctx, owner_symbol->name);
        emit_pending_call_arguments(ctx, call);
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "STRUCT_STATIC_CALL", {
            slot(out),
            slot(def_slot),
            string_immediate(member->member),
        });
        return slot(out);
    }

    std::optional<std::string> emit_namespace_call(FunctionContext& ctx,
                                                   const CallExpression& call,
                                                   const std::string& callee) {
        const std::string root = first_path_segment(callee);
        if (root == callee) {
            return std::nullopt;
        }
        const Symbol* root_symbol = semantics_.symbols.resolve_global(root);
        const Symbol* fn_symbol = semantics_.symbols.resolve_global(callee);
        if (root_symbol == nullptr || root_symbol->kind != SymbolKind::Namespace ||
            fn_symbol == nullptr || fn_symbol->kind != SymbolKind::Function) {
            return std::nullopt;
        }
        const std::size_t ns_slot = ensure_namespace(ctx, root);
        emit_pending_call_arguments(ctx, call);
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "NAMESPACE_CALL", {
            slot(out),
            slot(ns_slot),
            string_immediate(path_after_first_segment(callee)),
        });
        return slot(out);
    }

    std::optional<std::string> emit_io_call(FunctionContext& ctx,
                                            const CallExpression& call,
                                            const std::string& callee) {
        if (callee == "IO.Out.print" || callee == "IO.Out.printLn" || callee == "IO.Out.println") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            emit_op(ctx, callee == "IO.Out.print" ? "PRINT" : "PRINTLN",
                    {emit_call_argument_value(ctx, call.arguments.front())});
            return std::string("#null");
        }
        if (callee == "IO.In.readFile") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, "READ_FILE", {slot(out), emit_call_argument_value(ctx, call.arguments.front())});
            return slot(out);
        }
        if (callee == "IO.In.fileExists") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#false");
            }
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, "FILE_EXISTS", {slot(out), emit_call_argument_value(ctx, call.arguments.front())});
            return slot(out);
        }
        if (callee == "IO.Out.writeFile" || callee == "IO.Out.appendFile" || callee == "IO.Out.writeJson") {
            if (!expect_argument_count(call, callee, 2)) {
                return std::string("#null");
            }
            const std::string opcode = callee == "IO.Out.writeFile" ? "WRITE_FILE" :
                                       (callee == "IO.Out.appendFile" ? "APPEND_FILE" : "JSON_FILE_DUMP");
            emit_op(ctx, opcode, {
                emit_call_argument_value(ctx, call.arguments[0]),
                emit_call_argument_value(ctx, call.arguments[1]),
            });
            return std::string("#null");
        }
        if (callee == "IO.Out.deleteFile") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            emit_op(ctx, "DELETE_FILE", {emit_call_argument_value(ctx, call.arguments.front())});
            return std::string("#null");
        }
        if (callee == "IO.In.readJson" || callee == "IO.In.parseJson") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, callee == "IO.In.readJson" ? "JSON_FILE_LOAD" : "JSON_STR_LOAD",
                    {slot(out), emit_call_argument_value(ctx, call.arguments.front())});
            return slot(out);
        }
        if (callee == "IO.Out.toJson") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, "JSON_STR_DUMP", {slot(out), emit_call_argument_value(ctx, call.arguments.front())});
            return slot(out);
        }
        if (callee == "IO.timeNow") {
            if (!expect_argument_count(call, callee, 0)) {
                return std::string("#null");
            }
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, "TIME_NOW", {slot(out)});
            return slot(out);
        }
        if (callee == "IO.sleep") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            emit_op(ctx, "SLEEP", {emit_call_argument_value(ctx, call.arguments.front())});
            return std::string("#null");
        }
        return std::nullopt;
    }

    bool expect_argument_count(const CallExpression& call, const std::string& callee, std::size_t expected) {
        if (call.arguments.size() == expected) {
            return true;
        }
        diagnostic(call, callee + " expects " + std::to_string(expected) + " argument(s), got " +
                         std::to_string(call.arguments.size()));
        return false;
    }

    std::string emit_bytecode_operation_call(FunctionContext& ctx, const CallExpression& call, const BytecodeOpInfo& op_info) {
        std::vector<std::string> args;
        for (const auto& arg : call.arguments) {
            args.push_back(emit_call_argument_value(ctx, arg));
        }
        std::string opcode(op_info.name);
        if (op_info.arity.has_value() && *op_info.arity == args.size()) {
            emit_op(ctx, opcode, std::move(args));
            return "#null";
        }
        std::size_t out = temp_slot(ctx);
        std::vector<std::string> operands{slot(out)};
        operands.insert(operands.end(), args.begin(), args.end());
        if (op_info.arity.has_value() && *op_info.arity != operands.size()) {
            diagnostic(call, "Bytecode function " + bytecode_callable_name(op_info.name) +
                             " maps to " + opcode + " and expects " + std::to_string(*op_info.arity) +
                             " operand(s), got " + std::to_string(operands.size()));
        }
        emit_op(ctx, opcode, std::move(operands));
        return slot(out);
    }

    std::string emit_bytecode_intrinsic(FunctionContext& ctx, const CallExpression& call, bool force_void) {
        if (call.arguments.empty()) {
            diagnostic(call, "bytecode intrinsic requires an opcode string");
            return "#null";
        }
        const LiteralExpression* op_literal = string_literal(call.arguments.front().value.get());
        if (op_literal == nullptr) {
            diagnostic(call, "bytecode intrinsic first argument must be a string opcode");
            return "#null";
        }
        const std::string opcode = upper_ascii(op_literal->token.lexeme);
        const BytecodeOpInfo* op_info = find_bytecode_operation(opcode);
        if (op_info == nullptr) {
            diagnostic(call, "Unknown bytecode opcode: " + opcode);
            return "#null";
        }

        std::vector<std::string> args;
        for (std::size_t i = 1; i < call.arguments.size(); i++) {
            args.push_back(emit_call_argument_value(ctx, call.arguments[i]));
        }

        if (force_void) {
            if (op_info->arity.has_value() && *op_info->arity != args.size()) {
                diagnostic(call, "Opcode " + opcode + " expects " + std::to_string(*op_info->arity) +
                                 " operand(s) for bytecodeVoid");
            }
            emit_op(ctx, opcode, std::move(args));
            return "#null";
        }

        if (op_info->arity.has_value() && *op_info->arity == args.size()) {
            emit_op(ctx, opcode, std::move(args));
            return "#null";
        }

        std::size_t out = temp_slot(ctx);
        std::vector<std::string> operands{slot(out)};
        operands.insert(operands.end(), args.begin(), args.end());
        if (op_info->arity.has_value() && *op_info->arity != operands.size()) {
            diagnostic(call, "Opcode " + opcode + " expects " + std::to_string(*op_info->arity) +
                             " operand(s), got " + std::to_string(operands.size()));
        }
        emit_op(ctx, opcode, std::move(operands));
        return slot(out);
    }

    std::string emit_struct_constructor(FunctionContext& ctx, const Symbol& symbol, const CallExpression& call) {
        std::size_t def_slot = ensure_struct_def(ctx, symbol.name);
        std::size_t out = temp_slot(ctx);
        std::vector<std::string> operands{slot(out), slot(def_slot)};
        for (const auto& arg : call.arguments) {
            if (arg.name.empty()) {
                operands.push_back(emit_call_argument_value(ctx, arg));
            } else {
                diagnostic(call, "Struct constructors do not support keyword arguments yet");
            }
        }
        emit_op(ctx, call.arguments.empty() ? "STRUCT_NEW" : "STRUCT_INIT", std::move(operands));
        return slot(out);
    }

    std::size_t ensure_namespace(FunctionContext& ctx, const std::string& root_name) {
        if (auto it = ctx.namespace_slots.find(root_name); it != ctx.namespace_slots.end()) {
            return it->second;
        }
        auto ns_it = namespaces_.find(root_name);
        if (ns_it == namespaces_.end()) {
            std::size_t placeholder = temp_slot(ctx);
            ctx.namespace_slots[root_name] = placeholder;
            emit_op(ctx, "NAMESPACE_NEW", {slot(placeholder), string_immediate(root_name)});
            return placeholder;
        }

        std::size_t ns_slot = temp_slot(ctx);
        ctx.namespace_slots[root_name] = ns_slot;
        emit_op(ctx, "NAMESPACE_NEW", {slot(ns_slot), string_immediate(root_name)});
        bind_namespace_members(ctx, *ns_it->second, root_name, "");
        return ns_slot;
    }

    void bind_namespace_members(FunctionContext& ctx,
                                const NamespaceDeclaration& ns,
                                const std::string& root_name,
                                const std::string& path_prefix) {
        std::size_t ns_slot = ensure_namespace(ctx, root_name);
        for (const auto& declaration : ns.declarations) {
            if (auto* fn = dynamic_cast<FunctionDeclaration*>(declaration.get())) {
                const std::string path = path_prefix.empty() ? fn->name : path_prefix + "." + fn->name;
                const std::string qualified = root_name + "." + path;
                const Symbol* symbol = semantics_.symbols.resolve_global(qualified);
                emit_op(ctx, "NAMESPACE_BIND_FN", {
                    slot(ns_slot),
                    string_immediate(path),
                    symbol == nullptr ? emitted_qualified_name(qualified) : symbol->emitted_name,
                });
            } else if (auto* var = dynamic_cast<VariableDeclaration*>(declaration.get())) {
                const std::string path = path_prefix.empty() ? var->name : path_prefix + "." + var->name;
                std::string value = var->initializer ? emit_expression(ctx, *var->initializer) : "#null";
                emit_op(ctx, "NAMESPACE_ADD", {slot(ns_slot), string_immediate(path), value});
            } else if (auto* nested = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                const std::string nested_prefix = path_prefix.empty() ? nested->name : path_prefix + "." + nested->name;
                bind_namespace_members(ctx, *nested, root_name, nested_prefix);
            }
        }
    }

    std::size_t ensure_struct_def(FunctionContext& ctx, const std::string& name) {
        if (auto it = ctx.struct_def_slots.find(name); it != ctx.struct_def_slots.end()) {
            return it->second;
        }
        std::size_t def_slot = temp_slot(ctx);
        ctx.struct_def_slots[name] = def_slot;
        emit_op(ctx, "STRUCT_DEF_NEW", {slot(def_slot)});
        emit_op(ctx, "STRUCT_DEF_NAME", {slot(def_slot), string_immediate(name)});
        auto ast_it = structs_.find(name);
        if (ast_it != structs_.end()) {
            if (ast_it->second->parent.has_value()) {
                std::size_t parent = ensure_struct_def(ctx, ast_it->second->parent->name);
                emit_op(ctx, "STRUCT_DEF_EXTEND", {slot(def_slot), slot(parent)});
            }
            for (const auto& field : ast_it->second->fields) {
                const Type type = field->type ? type_from_ref(*field->type) : Type::any();
                if (field->default_value) {
                    emit_op(ctx, "STRUCT_DEF_FIELD_DEFAULT", {
                        slot(def_slot),
                        string_immediate(field->name),
                        string_immediate(type_to_bytecode_name(type)),
                        emit_expression(ctx, *field->default_value),
                    });
                } else {
                    emit_op(ctx, "STRUCT_DEF_FIELD", {
                        slot(def_slot),
                        string_immediate(field->name),
                        string_immediate(type_to_bytecode_name(type)),
                    });
                }
                if (field->immutable) {
                    emit_op(ctx, "STRUCT_DEF_FIELD_IMMUTABLE", {
                        slot(def_slot),
                        string_immediate(field->name),
                        "#true",
                    });
                }
                if (field->visibility != Visibility::Public) {
                    emit_op(ctx, "STRUCT_DEF_FIELD_VISIBILITY", {
                        slot(def_slot),
                        string_immediate(field->name),
                        string_immediate(visibility_name(field->visibility)),
                    });
                }
            }
            for (const auto& method : ast_it->second->methods) {
                if (method->function) {
                    emit_op(ctx, method->is_static ? "STRUCT_DEF_STATIC_METHOD" : "STRUCT_DEF_METHOD", {
                        slot(def_slot),
                        string_immediate(method->function->name),
                        method->function->name.empty() ? "" : name + "_" + method->function->name,
                    });
                }
            }
            for (const TypeRef& interface : ast_it->second->interfaces) {
                std::size_t iface = ensure_interface_def(ctx, interface.name);
                emit_op(ctx, "STRUCT_DEF_IMPLEMENT", {slot(def_slot), slot(iface)});
            }
        }
        emit_op(ctx, "STRUCT_DEF_SEAL", {slot(def_slot)});
        return def_slot;
    }

    std::size_t ensure_interface_def(FunctionContext& ctx, const std::string& name) {
        if (auto it = ctx.interface_def_slots.find(name); it != ctx.interface_def_slots.end()) {
            return it->second;
        }
        std::size_t def_slot = temp_slot(ctx);
        ctx.interface_def_slots[name] = def_slot;
        emit_op(ctx, "INTERFACE_NEW", {slot(def_slot)});
        emit_op(ctx, "INTERFACE_NAME", {slot(def_slot), string_immediate(name)});
        auto ast_it = interfaces_.find(name);
        if (ast_it != interfaces_.end()) {
            for (const auto& method : ast_it->second->methods) {
                emit_op(ctx, "INTERFACE_METHOD", {slot(def_slot), string_immediate(method->name)});
            }
        }
        return def_slot;
    }

    std::string emit_list(FunctionContext& ctx, const ListExpression& list) {
        if (list.elements.size() == 1) {
            if (auto* range = dynamic_cast<RangeExpression*>(list.elements.front().get())) {
                return emit_range_list(ctx, *range);
            }
        }
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "LIST_NEW", {slot(out), "#0"});
        for (const auto& item : list.elements) {
            emit_op(ctx, "LIST_PUSH", {slot(out), emit_expression(ctx, *item)});
        }
        return slot(out);
    }

    std::string emit_map(FunctionContext& ctx, const MapExpression& map) {
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "MAP_NEW", {slot(out)});
        for (const MapEntry& entry : map.entries) {
            emit_op(ctx, "MAP_SET", {
                slot(out),
                entry.key ? emit_expression(ctx, *entry.key) : string_immediate(""),
                entry.value ? emit_expression(ctx, *entry.value) : "#null",
            });
        }
        return slot(out);
    }

    std::string emit_set(FunctionContext& ctx, const SetExpression& set) {
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "SET_NEW", {slot(out)});
        for (const auto& item : set.elements) {
            emit_op(ctx, "SET_ADD", {slot(out), emit_expression(ctx, *item)});
        }
        return slot(out);
    }

    std::string emit_vector(FunctionContext& ctx, const VectorExpression& vec) {
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "VEC_NEW", {slot(out), "#0"});
        for (const auto& item : vec.elements) {
            emit_op(ctx, "VEC_PUSH", {slot(out), emit_expression(ctx, *item)});
        }
        return slot(out);
    }

    std::string emit_matrix(FunctionContext& ctx, const MatrixExpression& mat) {
        std::size_t row_count = mat.rows.size();
        std::size_t col_count = 0;
        if (!mat.rows.empty()) {
            if (auto* first_row = dynamic_cast<ListExpression*>(mat.rows.front().get())) {
                col_count = first_row->elements.size();
            }
        }
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "MAT_NEW", {slot(out), "#" + std::to_string(row_count), "#" + std::to_string(col_count)});
        for (std::size_t row = 0; row < mat.rows.size(); row++) {
            auto* row_list = dynamic_cast<ListExpression*>(mat.rows[row].get());
            if (row_list == nullptr) {
                continue;
            }
            for (std::size_t col = 0; col < row_list->elements.size(); col++) {
                const std::size_t index = row * col_count + col;
                emit_op(ctx, "MAT_SET", {
                    slot(out),
                    "#" + std::to_string(index),
                    emit_expression(ctx, *row_list->elements[col]),
                });
            }
        }
        return slot(out);
    }

    std::string emit_range_list(FunctionContext& ctx, const RangeExpression& range) {
        std::size_t list_slot = temp_slot(ctx);
        std::size_t index_slot = temp_slot(ctx);
        std::size_t step_slot = temp_slot(ctx);
        std::string start = range.start ? emit_expression(ctx, *range.start) : "#0";
        std::string end = range.end ? emit_expression(ctx, *range.end) : "#0";
        std::string step = range.step ? emit_expression(ctx, *range.step) : "#1";
        emit_op(ctx, "LIST_NEW", {slot(list_slot), "#0"});
        emit_op(ctx, "STORE", {slot(index_slot), start});
        emit_op(ctx, "STORE", {slot(step_slot), step});
        const std::string positive_label = make_label(ctx, "range_positive");
        const std::string negative_label = make_label(ctx, "range_negative");
        const std::string end_label = make_label(ctx, "end_range_list");
        emit_op(ctx, "JMP_EQ", {end_label, slot(step_slot), "#0"});
        emit_op(ctx, "JMP_GT", {positive_label, slot(step_slot), "#0"});

        emit_label(ctx, negative_label);
        emit_op(ctx, range.inclusive ? "JMP_LT" : "JMP_LTE", {end_label, slot(index_slot), end});
        emit_op(ctx, "LIST_PUSH", {slot(list_slot), slot(index_slot)});
        emit_op(ctx, "ADD", {slot(index_slot), slot(index_slot), slot(step_slot)});
        emit_op(ctx, "JMP", {negative_label});

        emit_label(ctx, positive_label);
        emit_op(ctx, range.inclusive ? "JMP_GT" : "JMP_GTE", {end_label, slot(index_slot), end});
        emit_op(ctx, "LIST_PUSH", {slot(list_slot), slot(index_slot)});
        emit_op(ctx, "ADD", {slot(index_slot), slot(index_slot), slot(step_slot)});
        emit_op(ctx, "JMP", {positive_label});

        emit_label(ctx, end_label);
        return slot(list_slot);
    }

    std::string dotted_name(const Expression* expr) const {
        if (auto* ident = dynamic_cast<const IdentifierExpression*>(expr)) {
            return ident->name;
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(expr)) {
            std::string left = dotted_name(member->object.get());
            return left.empty() ? member->member : left + "." + member->member;
        }
        return "";
    }

    const Program& program_;
    const SemanticResult& semantics_;
    EmitResult result_;
    std::unordered_map<std::string, const StructDeclaration*> structs_;
    std::unordered_map<std::string, const InterfaceDeclaration*> interfaces_;
    std::unordered_map<std::string, const NamespaceDeclaration*> namespaces_;
    std::unordered_map<std::string, std::size_t> emitted_function_counts_;
};

} // namespace

EmitResult emit_bytecode(const Program& program, const SemanticResult& semantics) {
    return BytecodeEmitter(program, semantics).emit();
}

} // namespace axiom
