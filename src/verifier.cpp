#include "verifier.hpp"

#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace axiom {
namespace {

bool is_void_type(const TypeRef& ref) {
    return ref.name == "Void" || ref.name == "void";
}

bool is_valid_assignment_target(const Expression& expression) {
    if (dynamic_cast<const IdentifierExpression*>(&expression) != nullptr ||
        dynamic_cast<const MemberExpression*>(&expression) != nullptr ||
        dynamic_cast<const IndexExpression*>(&expression) != nullptr) {
        return true;
    }
    if (auto* list = dynamic_cast<const ListExpression*>(&expression)) {
        for (const auto& element : list->elements) {
            const Expression* target = element.get();
            if (auto* spread = dynamic_cast<const SpreadExpression*>(target)) {
                target = spread->value.get();
            }
            if (target == nullptr || !is_valid_assignment_target(*target)) {
                return false;
            }
        }
        return !list->elements.empty();
    }
    return false;
}

bool has_decorator(const std::vector<Decorator>& decorators, const std::string& name) {
    for (const Decorator& decorator : decorators) {
        if (decorator.name == name) {
            return true;
        }
    }
    return false;
}

class Verifier {
public:
    VerificationResult run(const Program& program) {
        verify_program_shape(program);
        return std::move(result_);
    }

private:
    struct FunctionLabels {
        std::unordered_map<std::string, SourceRange> labels;
        std::vector<const GotoStatement*> gotos;
    };

    void diagnostic(SourceRange range, std::string code, std::string message) {
        VerificationDiagnostic diag;
        diag.code = std::move(code);
        diag.message = std::move(message);
        diag.range = std::move(range);
        result_.diagnostics.push_back(std::move(diag));
    }

    void diagnostic(const AstNode& node, std::string code, std::string message) {
        diagnostic(node.range, std::move(code), std::move(message));
    }

    void diagnostic(const TypeRef& ref, std::string code, std::string message) {
        diagnostic(ref.range, std::move(code), std::move(message));
    }

    void verify_program_shape(const Program& program) {
        bool module_allowed = true;
        bool saw_module = false;
        std::unordered_set<std::string> top_level_names;
        FunctionLabels top_level_labels;
        FunctionLabels* previous_labels = current_labels_;
        current_labels_ = &top_level_labels;

        for (const auto& declaration : program.declarations) {
            if (!declaration) {
                continue;
            }

            if (auto* module = dynamic_cast<const ModuleDeclaration*>(declaration.get())) {
                if (!module_allowed) {
                    diagnostic(*module, "AXV1001", "`module` must appear before declarations and statements");
                }
                if (saw_module) {
                    diagnostic(*module, "AXV1002", "Only one `module` declaration is allowed");
                }
                saw_module = true;
                continue;
            }

            if (!dynamic_cast<const UseDeclaration*>(declaration.get()) &&
                !dynamic_cast<const ExportDeclaration*>(declaration.get()) &&
                !dynamic_cast<const TypeAliasDeclaration*>(declaration.get())) {
                module_allowed = false;
            }

            if (std::string name = declaration_name(*declaration); !name.empty()) {
                if (!top_level_names.insert(name).second) {
                    diagnostic(*declaration, "AXV1003", "Duplicate top-level declaration `" + name + "`");
                }
            }

            verify_statement(*declaration, Context::TopLevel);
        }

        for (const GotoStatement* jump : top_level_labels.gotos) {
            if (!top_level_labels.labels.contains(jump->label)) {
                diagnostic(*jump, "AXV1208", "`goto` references unknown label `" + jump->label + "`");
            }
        }
        current_labels_ = previous_labels;
    }

    enum class Context {
        TopLevel,
        Namespace,
        Function,
        Block,
    };

    std::string declaration_name(const Statement& statement) const {
        if (auto* alias = dynamic_cast<const TypeAliasDeclaration*>(&statement)) {
            return alias->name;
        }
        if (auto* ns = dynamic_cast<const NamespaceDeclaration*>(&statement)) {
            return ns->name;
        }
        if (auto* var = dynamic_cast<const VariableDeclaration*>(&statement)) {
            return var->name;
        }
        if (auto* fn = dynamic_cast<const FunctionDeclaration*>(&statement)) {
            return fn->name;
        }
        if (auto* st = dynamic_cast<const StructDeclaration*>(&statement)) {
            return st->name;
        }
        if (auto* iface = dynamic_cast<const InterfaceDeclaration*>(&statement)) {
            return iface->name;
        }
        return "";
    }

    void verify_statement(const Statement& statement, Context context) {
        if (auto* use = dynamic_cast<const UseDeclaration*>(&statement)) {
            if (context != Context::TopLevel) {
                diagnostic(*use, "AXV1101", "`use` declarations are only valid at the top level");
            }
            if (use->module.empty()) {
                diagnostic(*use, "AXV1102", "`use` declaration requires a module name");
            }
            return;
        }
        if (auto* exported = dynamic_cast<const ExportDeclaration*>(&statement)) {
            if (context != Context::TopLevel) {
                diagnostic(*exported, "AXV1103", "`export` declarations are only valid at the top level");
            }
            if (exported->symbol.empty()) {
                diagnostic(*exported, "AXV1104", "`export` declaration requires a symbol name");
            }
            return;
        }
        if (auto* alias = dynamic_cast<const TypeAliasDeclaration*>(&statement)) {
            if (context != Context::TopLevel) {
                diagnostic(*alias, "AXV1105", "`typealias` declarations are only valid at the top level");
            }
            verify_type(alias->target);
            return;
        }
        if (auto* ns = dynamic_cast<const NamespaceDeclaration*>(&statement)) {
            verify_namespace(*ns);
            return;
        }
        if (auto* var = dynamic_cast<const VariableDeclaration*>(&statement)) {
            verify_variable(*var);
            return;
        }
        if (auto* fn = dynamic_cast<const FunctionDeclaration*>(&statement)) {
            verify_function(*fn);
            return;
        }
        if (auto* st = dynamic_cast<const StructDeclaration*>(&statement)) {
            verify_struct(*st);
            return;
        }
        if (auto* iface = dynamic_cast<const InterfaceDeclaration*>(&statement)) {
            verify_interface(*iface);
            return;
        }
        if (auto* block = dynamic_cast<const BlockStatement*>(&statement)) {
            verify_block(block, context == Context::Function ? Context::Function : Context::Block);
            return;
        }
        if (auto* ret = dynamic_cast<const ReturnStatement*>(&statement)) {
            if (function_depth_ == 0) {
                diagnostic(*ret, "AXV1201", "`ret` is only valid inside a function");
            }
            verify_expression(ret->value.get());
            return;
        }
        if (auto* loop = dynamic_cast<const ForInStatement*>(&statement)) {
            verify_for_in(*loop);
            return;
        }
        if (auto* branch = dynamic_cast<const IfStatement*>(&statement)) {
            verify_expression(branch->condition.get());
            verify_block(branch->then_branch.get(), Context::Block);
            verify_block(branch->else_branch.get(), Context::Block);
            return;
        }
        if (auto* loop = dynamic_cast<const WhileStatement*>(&statement)) {
            verify_expression(loop->condition.get());
            loop_depth_++;
            verify_block(loop->body.get(), Context::Block);
            loop_depth_--;
            verify_block(loop->else_branch.get(), Context::Block);
            return;
        }
        if (auto* loop = dynamic_cast<const DoWhileStatement*>(&statement)) {
            loop_depth_++;
            verify_block(loop->body.get(), Context::Block);
            loop_depth_--;
            verify_expression(loop->condition.get());
            verify_block(loop->else_branch.get(), Context::Block);
            return;
        }
        if (auto* break_stmt = dynamic_cast<const BreakStatement*>(&statement)) {
            if (loop_depth_ == 0) {
                diagnostic(*break_stmt, "AXV1202", "`break` is only valid inside a loop");
            }
            return;
        }
        if (auto* continue_stmt = dynamic_cast<const ContinueStatement*>(&statement)) {
            if (loop_depth_ == 0) {
                diagnostic(*continue_stmt, "AXV1203", "`continue` is only valid inside a loop");
            }
            return;
        }
        if (auto* thrown = dynamic_cast<const ThrowStatement*>(&statement)) {
            if (!thrown->value) {
                diagnostic(*thrown, "AXV1204", "`throw` requires a value");
            }
            verify_expression(thrown->value.get());
            return;
        }
        if (auto* handled = dynamic_cast<const TryStatement*>(&statement)) {
            verify_block(handled->body.get(), Context::Block);
            verify_block(handled->catch_body.get(), Context::Block);
            verify_block(handled->finally_body.get(), Context::Block);
            return;
        }
        if (auto* label = dynamic_cast<const LabelStatement*>(&statement)) {
            if (current_labels_ == nullptr) {
                diagnostic(*label, "AXV1205", "`label` is only valid at the top level or inside a function");
                return;
            }
            if (!current_labels_->labels.emplace(label->name, label->range).second) {
                diagnostic(*label, "AXV1206", "Duplicate label `" + label->name + "` in function");
            }
            return;
        }
        if (auto* jump = dynamic_cast<const GotoStatement*>(&statement)) {
            if (current_labels_ == nullptr) {
                diagnostic(*jump, "AXV1207", "`goto` is only valid at the top level or inside a function");
                return;
            }
            current_labels_->gotos.push_back(jump);
            return;
        }
        if (auto* expr = dynamic_cast<const ExpressionStatement*>(&statement)) {
            verify_expression(expr->expression.get());
        }
    }

    void verify_namespace(const NamespaceDeclaration& ns) {
        std::unordered_set<std::string> names;
        for (const auto& declaration : ns.declarations) {
            if (!declaration) {
                continue;
            }
            if (!dynamic_cast<const FunctionDeclaration*>(declaration.get()) &&
                !dynamic_cast<const VariableDeclaration*>(declaration.get()) &&
                !dynamic_cast<const NamespaceDeclaration*>(declaration.get())) {
                diagnostic(*declaration, "AXV1301",
                           "Namespaces may only contain functions, variables, or nested namespaces");
            }
            if (std::string name = declaration_name(*declaration); !name.empty()) {
                if (!names.insert(name).second) {
                    diagnostic(*declaration, "AXV1302", "Duplicate namespace member `" + name + "`");
                }
            }
            verify_statement(*declaration, Context::Namespace);
        }
    }

    void verify_variable(const VariableDeclaration& var) {
        if (var.type) {
            verify_type(*var.type);
        }
        if (!var.initializer) {
            diagnostic(var, "AXV1401", "Variable declaration `" + var.name + "` requires an initializer");
        }
        verify_expression(var.initializer.get());
    }

    void verify_function(const FunctionDeclaration& fn) {
        verify_parameters(fn.parameters, fn.range);
        if (fn.return_type) {
            verify_type(*fn.return_type);
        }
        const bool lowered = has_decorator(fn.decorators, "lower");
        if (fn.lowered_body && !lowered) {
            diagnostic(fn, "AXV1502", "Only @lower functions may use `...` in place of a body");
        }
        if (lowered && !fn.lowered_body) {
            diagnostic(fn, "AXV1503", "@lower functions must use `...` instead of a bytecode wrapper body");
        }

        FunctionLabels labels;
        FunctionLabels* previous_labels = current_labels_;
        current_labels_ = &labels;
        function_depth_++;
        if (!fn.lowered_body) {
            verify_block(fn.body.get(), Context::Function);
        }
        function_depth_--;
        current_labels_ = previous_labels;

        for (const GotoStatement* jump : labels.gotos) {
            if (!labels.labels.contains(jump->label)) {
                diagnostic(*jump, "AXV1208", "`goto` references unknown label `" + jump->label + "`");
            }
        }

        if (!fn.lowered_body &&
            fn.return_type &&
            !is_void_type(*fn.return_type) &&
            !block_always_terminates(fn.body.get())) {
            diagnostic(fn, "AXV1501", "Function `" + fn.name + "` must return a value on every path");
        }
    }

    void verify_struct(const StructDeclaration& st) {
        if (st.parent) {
            verify_type(*st.parent);
        }
        for (const TypeRef& interface : st.interfaces) {
            verify_type(interface);
        }

        std::unordered_set<std::string> fields;
        for (const auto& field : st.fields) {
            if (!field) {
                continue;
            }
            if (!fields.insert(field->name).second) {
                diagnostic(*field, "AXV1601", "Duplicate field `" + field->name + "` in struct `" + st.name + "`");
            }
            if (field->type) {
                verify_type(*field->type);
            }
            verify_expression(field->default_value.get());
        }

        std::unordered_set<std::string> instance_methods;
        std::unordered_set<std::string> static_methods;
        for (const auto& method : st.methods) {
            if (!method || !method->function) {
                continue;
            }
            std::unordered_set<std::string>& names = method->is_static ? static_methods : instance_methods;
            if (!names.insert(method->function->name).second) {
                diagnostic(*method, "AXV1602", "Duplicate method `" + method->function->name +
                                             "` in struct `" + st.name + "`");
            }
            verify_function(*method->function);
        }
    }

    void verify_interface(const InterfaceDeclaration& iface) {
        std::unordered_set<std::string> names;
        for (const auto& method : iface.methods) {
            if (!method) {
                continue;
            }
            if (!names.insert(method->name).second) {
                diagnostic(*method, "AXV1701", "Duplicate method `" + method->name +
                                             "` in interface `" + iface.name + "`");
            }
            verify_parameters(method->parameters, method->range);
            if (method->return_type) {
                verify_type(*method->return_type);
            }
        }
    }

    void verify_for_in(const ForInStatement& loop) {
        if (loop.binding.empty()) {
            diagnostic(loop, "AXV1801", "For-loop requires a binding name");
        }
        verify_expression(loop.iterable.get());
        loop_depth_++;
        verify_block(loop.body.get(), Context::Block);
        loop_depth_--;
        verify_block(loop.else_branch.get(), Context::Block);
    }

    void verify_block(const BlockStatement* block, Context context) {
        if (block == nullptr) {
            return;
        }
        bool terminated = false;
        for (const auto& statement : block->statements) {
            if (!statement) {
                continue;
            }
            if (terminated) {
                diagnostic(*statement, "AXV1901", "Unreachable statement");
            }
            verify_statement(*statement, context);
            terminated = terminated || statement_terminates(*statement);
        }
    }

    void verify_parameters(const std::vector<Parameter>& parameters, const SourceRange& range) {
        std::unordered_set<std::string> names;
        bool saw_default = false;
        bool saw_keyword_only = false;
        for (const Parameter& parameter : parameters) {
            if (parameter.name.empty()) {
                diagnostic(range, "AXV2001", "Parameter requires a name");
            } else if (!names.insert(parameter.name).second) {
                diagnostic(parameter.range, "AXV2002", "Duplicate parameter `" + parameter.name + "`");
            }
            if (parameter.type) {
                verify_type(*parameter.type);
            }
            if (parameter.default_value) {
                saw_default = true;
                verify_expression(parameter.default_value.get());
            } else if (saw_default && !parameter.keyword_only) {
                diagnostic(parameter.range, "AXV2003",
                           "Required positional parameter `" + parameter.name +
                           "` cannot follow a parameter with a default value");
            }
            if (parameter.keyword_only) {
                saw_keyword_only = true;
            } else if (saw_keyword_only) {
                diagnostic(parameter.range, "AXV2004",
                           "Positional parameter `" + parameter.name + "` cannot follow keyword-only parameters");
            }
        }
    }

    void verify_type(const TypeRef& type) {
        if (!type.union_members.empty()) {
            if (type.union_members.size() < 2) {
                diagnostic(type, "AXV2104", "Union types require at least two member types");
            }
            for (const TypeRef& member : type.union_members) {
                verify_type(member);
            }
            return;
        }
        if (type.name.empty()) {
            diagnostic(type, "AXV2101", "Expected type name");
        }
        if ((type.name == "Map" || type.name == "map") && type.generic_arguments.size() > 2) {
            diagnostic(type, "AXV2102", "`Map` accepts at most 2 generic arguments");
        } else if ((type.name == "List" || type.name == "Set" ||
                    type.name == "list" || type.name == "set") &&
                   type.generic_arguments.size() > 1) {
            diagnostic(type, "AXV2103", "`" + type.name + "` accepts at most 1 generic argument");
        }
        for (const TypeRef& argument : type.generic_arguments) {
            verify_type(argument);
        }
    }

    void verify_expression(const Expression* expression) {
        if (expression == nullptr) {
            return;
        }
        if (auto* unary = dynamic_cast<const UnaryExpression*>(expression)) {
            verify_expression(unary->operand.get());
        } else if (auto* conditional = dynamic_cast<const ConditionalExpression*>(expression)) {
            verify_expression(conditional->condition.get());
            verify_expression(conditional->then_branch.get());
            verify_expression(conditional->else_branch.get());
        } else if (auto* type_check = dynamic_cast<const TypeCheckExpression*>(expression)) {
            verify_expression(type_check->value.get());
            verify_type(type_check->target_type);
        } else if (auto* cast = dynamic_cast<const CastExpression*>(expression)) {
            verify_expression(cast->value.get());
            verify_type(cast->target_type);
        } else if (auto* spread = dynamic_cast<const SpreadExpression*>(expression)) {
            verify_expression(spread->value.get());
        } else if (auto* binary = dynamic_cast<const BinaryExpression*>(expression)) {
            verify_expression(binary->left.get());
            verify_expression(binary->right.get());
        } else if (auto* assignment = dynamic_cast<const AssignmentExpression*>(expression)) {
            if (!assignment->target || !is_valid_assignment_target(*assignment->target)) {
                diagnostic(*assignment, "AXV2201", "Left side of assignment must be a variable, field, or index");
            }
            verify_expression(assignment->target.get());
            verify_expression(assignment->value.get());
        } else if (auto* call = dynamic_cast<const CallExpression*>(expression)) {
            verify_expression(call->callee.get());
            verify_call_arguments(*call);
        } else if (auto* fn = dynamic_cast<const FunctionExpression*>(expression)) {
            verify_parameters(fn->parameters, fn->range);
            function_depth_++;
            verify_block(fn->body.get(), Context::Function);
            function_depth_--;
        } else if (auto* member = dynamic_cast<const MemberExpression*>(expression)) {
            verify_expression(member->object.get());
            if (member->member.empty()) {
                diagnostic(*member, "AXV2202", "Member access requires a member name");
            }
        } else if (auto* index = dynamic_cast<const IndexExpression*>(expression)) {
            verify_expression(index->object.get());
            verify_expression(index->index.get());
        } else if (auto* list = dynamic_cast<const ListExpression*>(expression)) {
            verify_expression_list(list->elements);
            verify_generator(list->generator_binding, list->generator_iterable.get(), list->generator_filter.get(), *list);
        } else if (auto* map = dynamic_cast<const MapExpression*>(expression)) {
            for (const MapEntry& entry : map->entries) {
                verify_expression(entry.key.get());
                verify_expression(entry.value.get());
            }
            verify_generator(map->generator_binding, map->generator_iterable.get(), map->generator_filter.get(), *map);
        } else if (auto* set = dynamic_cast<const SetExpression*>(expression)) {
            verify_expression_list(set->elements);
            verify_generator(set->generator_binding, set->generator_iterable.get(), set->generator_filter.get(), *set);
        } else if (auto* vector = dynamic_cast<const VectorExpression*>(expression)) {
            verify_expression_list(vector->elements);
            verify_generator(vector->generator_binding, vector->generator_iterable.get(), vector->generator_filter.get(), *vector);
        } else if (auto* matrix = dynamic_cast<const MatrixExpression*>(expression)) {
            verify_expression_list(matrix->rows);
            verify_generator(matrix->generator_binding, matrix->generator_iterable.get(), matrix->generator_filter.get(), *matrix);
        } else if (auto* range = dynamic_cast<const RangeExpression*>(expression)) {
            verify_expression(range->start.get());
            verify_expression(range->end.get());
            verify_expression(range->step.get());
        }
    }

    void verify_expression_list(const std::vector<std::unique_ptr<Expression>>& expressions) {
        for (const auto& expression : expressions) {
            verify_expression(expression.get());
        }
    }

    void verify_generator(const std::string& binding,
                          const Expression* iterable,
                          const Expression* filter,
                          const AstNode& node) {
        if (!binding.empty() && iterable == nullptr) {
            diagnostic(node, "AXV2203", "Comprehension binding requires an iterable expression");
        }
        verify_expression(iterable);
        verify_expression(filter);
    }

    void verify_call_arguments(const CallExpression& call) {
        std::unordered_set<std::string> names;
        bool saw_named = false;
        for (const CallArgument& argument : call.arguments) {
            if (!argument.name.empty()) {
                saw_named = true;
                if (!names.insert(argument.name).second) {
                    diagnostic(argument.range, "AXV2301", "Duplicate argument `" + argument.name + "`");
                }
            } else if (saw_named) {
                diagnostic(argument.range, "AXV2302", "Positional arguments cannot follow named arguments");
            }
            verify_expression(argument.value.get());
        }
    }

    bool block_always_terminates(const BlockStatement* block) const {
        if (block == nullptr) {
            return false;
        }
        for (const auto& statement : block->statements) {
            if (statement && statement_terminates(*statement)) {
                return true;
            }
        }
        return false;
    }

    bool statement_terminates(const Statement& statement) const {
        if (dynamic_cast<const ReturnStatement*>(&statement) != nullptr ||
            dynamic_cast<const ThrowStatement*>(&statement) != nullptr ||
            dynamic_cast<const GotoStatement*>(&statement) != nullptr) {
            return true;
        }
        if (auto* block = dynamic_cast<const BlockStatement*>(&statement)) {
            return block_always_terminates(block);
        }
        if (auto* branch = dynamic_cast<const IfStatement*>(&statement)) {
            return block_always_terminates(branch->then_branch.get()) &&
                   block_always_terminates(branch->else_branch.get());
        }
        if (auto* handled = dynamic_cast<const TryStatement*>(&statement)) {
            return block_always_terminates(handled->finally_body.get()) ||
                   (block_always_terminates(handled->body.get()) &&
                    block_always_terminates(handled->catch_body.get()));
        }
        return false;
    }

    VerificationResult result_;
    int function_depth_ = 0;
    int loop_depth_ = 0;
    FunctionLabels* current_labels_ = nullptr;
};

} // namespace

VerificationResult verify_program(const Program& program) {
    return Verifier().run(program);
}

} // namespace axiom
