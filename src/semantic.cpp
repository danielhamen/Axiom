#include "semantic.hpp"

#include "bytecode_ops.hpp"

#include <unordered_set>

namespace axiom {

namespace {

std::unordered_set<std::string> bytecode_categories() {
    std::unordered_set<std::string> categories;
    for (const BytecodeOpInfo& op : bytecode_operations()) {
        categories.insert(std::string(op.category));
    }
    return categories;
}

std::string qualified_name(const std::string& prefix, const std::string& name) {
    return prefix.empty() ? name : prefix + "." + name;
}

std::string emitted_qualified_name(std::string name) {
    for (char& ch : name) {
        if (ch == '.') {
            ch = '_';
        }
    }
    return mangle_function_name(name);
}

bool is_bytecode_category(const std::string& name) {
    static const std::unordered_set<std::string> categories = bytecode_categories();
    return categories.contains(name);
}

bool is_io_callable(const std::string& callee) {
    return callee == "IO.Out.print" ||
           callee == "IO.Out.printLn" ||
           callee == "IO.Out.println" ||
           callee == "IO.In.readFile" ||
           callee == "IO.In.fileExists" ||
           callee == "IO.In.readJson" ||
           callee == "IO.In.parseJson" ||
           callee == "IO.Out.writeFile" ||
           callee == "IO.Out.appendFile" ||
           callee == "IO.Out.deleteFile" ||
           callee == "IO.Out.writeJson" ||
           callee == "IO.Out.toJson" ||
           callee == "IO.timeNow" ||
           callee == "IO.sleep";
}

Type io_call_type(const std::string& callee) {
    if (callee == "IO.In.readFile" || callee == "IO.Out.toJson") {
        return Type::primitive(TypeKind::String);
    }
    if (callee == "IO.In.fileExists") {
        return Type::primitive(TypeKind::Boolean);
    }
    if (callee == "IO.In.readJson" || callee == "IO.In.parseJson" || callee == "IO.timeNow") {
        return Type::any();
    }
    return Type::void_type();
}

class SemanticAnalyzer {
public:
    SemanticResult analyze(const Program& program) {
        declare_builtins();
        collect_globals(program);
        bool module_allowed = true;
        for (const auto& declaration : program.declarations) {
            if (auto* module = dynamic_cast<ModuleDeclaration*>(declaration.get())) {
                if (!module_allowed) {
                    diagnostic(*module, "`module` must appear before functions, structs, variables, and statements");
                }
                if (!result_.module_name.empty()) {
                    diagnostic(*module, "Module already declared: " + result_.module_name);
                } else {
                    result_.module_name = module->name;
                }
                continue;
            }
            if (!dynamic_cast<UseDeclaration*>(declaration.get())) {
                module_allowed = false;
            }
            analyze_statement(*declaration);
        }
        return std::move(result_);
    }

private:
    void diagnostic(const AstNode& node, std::string message) {
        SemanticDiagnostic diag;
        diag.message = std::move(message);
        diag.range = node.range;
        result_.diagnostics.push_back(std::move(diag));
    }

    void declare_builtins() {
        declare_function("bytecode", Type::any());
        declare_function("bytecodeVoid", Type::void_type());
    }

    void declare_function(const std::string& name, Type return_type) {
        Symbol symbol;
        symbol.kind = SymbolKind::Function;
        symbol.name = name;
        symbol.emitted_name = mangle_function_name(name);
        symbol.type = std::move(return_type);
        result_.symbols.declare(std::move(symbol));
    }

    void collect_globals(const Program& program) {
        for (const auto& declaration : program.declarations) {
            if (auto* fn = dynamic_cast<FunctionDeclaration*>(declaration.get())) {
                collect_function_symbol(*fn, fn->name, mangle_function_name(fn->name));
            } else if (auto* iface = dynamic_cast<InterfaceDeclaration*>(declaration.get())) {
                Symbol symbol;
                symbol.kind = SymbolKind::Interface;
                symbol.name = iface->name;
                symbol.type = Type{TypeKind::Interface, iface->name};
                for (const auto& method : iface->methods) {
                    symbol.fields.push_back(StructFieldSymbol{
                        method->name,
                        method->return_type ? type_from_ref(*method->return_type) : Type::any(),
                        true,
                    });
                }
                if (!result_.symbols.declare(std::move(symbol))) {
                    diagnostic(*iface, "Duplicate global symbol: " + iface->name);
                }
            } else if (auto* st = dynamic_cast<StructDeclaration*>(declaration.get())) {
                Symbol symbol;
                symbol.kind = SymbolKind::Struct;
                symbol.name = st->name;
                symbol.type = Type::struct_type(st->name);
                std::unordered_set<std::string> fields;
                for (const auto& field : st->fields) {
                    if (!fields.insert(field->name).second) {
                        diagnostic(*field, "Duplicate field in struct " + st->name + ": " + field->name);
                    }
                    symbol.fields.push_back(StructFieldSymbol{
                        field->name,
                        field->type ? type_from_ref(*field->type) : Type::any(),
                        field->immutable,
                    });
                }
                if (!result_.symbols.declare(std::move(symbol))) {
                    diagnostic(*st, "Duplicate global symbol: " + st->name);
                }
                for (const auto& method : st->methods) {
                    if (!method->function) {
                        continue;
                    }
                    collect_struct_method_symbol(*st, *method);
                }
            } else if (auto* ns = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                collect_namespace_symbols(*ns, "");
            }
        }
    }

    void collect_function_symbol(const FunctionDeclaration& fn,
                                 const std::string& source_name,
                                 const std::string& emitted_name) {
        Symbol symbol;
        symbol.kind = SymbolKind::Function;
        symbol.name = source_name;
        symbol.emitted_name = unique_emitted_name(source_name, emitted_name);
        symbol.type = fn.return_type ? type_from_ref(*fn.return_type) : Type::any();
        for (const Parameter& parameter : fn.parameters) {
            symbol.parameters.push_back(ParameterSymbol{
                parameter.name,
                parameter.type ? type_from_ref(*parameter.type) : Type::any(),
                parameter.default_value != nullptr,
                parameter.keyword_only,
            });
        }
        result_.function_overloads[source_name].push_back(symbol);
        if (!result_.symbols.declare(symbol)) {
            const Symbol* existing = result_.symbols.resolve_global(source_name);
            if (existing == nullptr || existing->kind != SymbolKind::Function) {
                diagnostic(fn, "Duplicate global symbol: " + source_name);
            }
        }
    }

    std::string unique_emitted_name(const std::string& source_name, const std::string& requested) {
        std::size_t& count = overload_counts_[source_name];
        std::string out = requested;
        if (count > 0) {
            out += "__" + std::to_string(count);
        }
        count++;
        return out;
    }

    void collect_struct_method_symbol(const StructDeclaration& st, const StructMethod& method) {
        if (!method.function) {
            return;
        }
        Symbol method_symbol;
        method_symbol.kind = SymbolKind::Function;
        method_symbol.name = st.name + "." + method.function->name;
        method_symbol.emitted_name = st.name + "_" + method.function->name;
        method_symbol.type = method.function->return_type ? type_from_ref(*method.function->return_type) : Type::any();
        method_symbol.static_method = method.is_static;
        if (!method.is_static) {
            method_symbol.parameters.push_back(ParameterSymbol{"self", Type::struct_type(st.name), false, false});
        }
        for (const Parameter& parameter : method.function->parameters) {
            method_symbol.parameters.push_back(ParameterSymbol{
                parameter.name,
                parameter.type ? type_from_ref(*parameter.type) : Type::any(),
                parameter.default_value != nullptr,
                parameter.keyword_only,
            });
        }
        result_.function_overloads[method_symbol.name].push_back(method_symbol);
        result_.symbols.declare(std::move(method_symbol));
    }

    void collect_namespace_symbols(const NamespaceDeclaration& ns, const std::string& prefix) {
        const std::string ns_name = qualified_name(prefix, ns.name);
        Symbol ns_symbol;
        ns_symbol.kind = SymbolKind::Namespace;
        ns_symbol.name = ns_name;
        ns_symbol.type = Type::any();
        if (!result_.symbols.declare(std::move(ns_symbol))) {
            diagnostic(ns, "Duplicate global namespace: " + ns_name);
        }
        for (const auto& declaration : ns.declarations) {
            if (auto* fn = dynamic_cast<FunctionDeclaration*>(declaration.get())) {
                const std::string name = qualified_name(ns_name, fn->name);
                collect_function_symbol(*fn, name, emitted_qualified_name(name));
            } else if (auto* var = dynamic_cast<VariableDeclaration*>(declaration.get())) {
                Symbol symbol;
                symbol.kind = SymbolKind::Variable;
                symbol.name = qualified_name(ns_name, var->name);
                symbol.type = var->type ? type_from_ref(*var->type) : Type::any();
                symbol.immutable = true;
                if (!result_.symbols.declare(std::move(symbol))) {
                    diagnostic(*var, "Duplicate namespace member: " + qualified_name(ns_name, var->name));
                }
            } else if (auto* nested = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                collect_namespace_symbols(*nested, ns_name);
            }
        }
    }

    void analyze_statement(const Statement& statement) {
        if (auto* use = dynamic_cast<const UseDeclaration*>(&statement)) {
            if (is_bytecode_category(use->module)) {
                result_.imports.insert(use->module);
            } else {
                result_.module_imports.insert(use->module);
            }
        } else if (auto* module = dynamic_cast<const ModuleDeclaration*>(&statement)) {
            if (in_function_ > 0) {
                diagnostic(*module, "`module` is only valid at the top level");
            }
        } else if (auto* var = dynamic_cast<const VariableDeclaration*>(&statement)) {
            analyze_variable(*var);
        } else if (auto* fn = dynamic_cast<const FunctionDeclaration*>(&statement)) {
            analyze_function(*fn, fn->name);
        } else if (auto* iface = dynamic_cast<const InterfaceDeclaration*>(&statement)) {
            analyze_interface(*iface);
        } else if (auto* st = dynamic_cast<const StructDeclaration*>(&statement)) {
            for (const auto& method : st->methods) {
                if (method->function) {
                    analyze_function(*method->function,
                                     st->name + "." + method->function->name,
                                     method->is_static ? "" : st->name);
                }
            }
        } else if (auto* ns = dynamic_cast<const NamespaceDeclaration*>(&statement)) {
            analyze_namespace(*ns, "");
        } else if (auto* block = dynamic_cast<const BlockStatement*>(&statement)) {
            analyze_block(*block);
        } else if (auto* ret = dynamic_cast<const ReturnStatement*>(&statement)) {
            analyze_return(*ret);
        } else if (auto* for_in = dynamic_cast<const ForInStatement*>(&statement)) {
            analyze_for_in(*for_in);
        } else if (auto* if_stmt = dynamic_cast<const IfStatement*>(&statement)) {
            analyze_if(*if_stmt);
        } else if (auto* while_stmt = dynamic_cast<const WhileStatement*>(&statement)) {
            analyze_while(*while_stmt);
        } else if (auto* break_stmt = dynamic_cast<const BreakStatement*>(&statement)) {
            if (loop_depth_ == 0) {
                diagnostic(*break_stmt, "`break` is only valid inside a loop");
            }
        } else if (auto* continue_stmt = dynamic_cast<const ContinueStatement*>(&statement)) {
            if (loop_depth_ == 0) {
                diagnostic(*continue_stmt, "`continue` is only valid inside a loop");
            }
        } else if (auto* throw_stmt = dynamic_cast<const ThrowStatement*>(&statement)) {
            if (throw_stmt->value) {
                infer_expression(*throw_stmt->value);
            }
        } else if (auto* try_stmt = dynamic_cast<const TryStatement*>(&statement)) {
            analyze_try(*try_stmt);
        } else if (dynamic_cast<const LabelStatement*>(&statement) || dynamic_cast<const GotoStatement*>(&statement)) {
            return;
        } else if (auto* expr = dynamic_cast<const ExpressionStatement*>(&statement)) {
            if (expr->expression) {
                infer_expression(*expr->expression);
            }
        }
    }

    void analyze_block(const BlockStatement& block) {
        result_.symbols.push_scope();
        for (const auto& statement : block.statements) {
            analyze_statement(*statement);
        }
        result_.symbols.pop_scope();
    }

    void analyze_variable(const VariableDeclaration& var) {
        Type declared = var.type ? type_from_ref(*var.type) : Type::unknown();
        Type init = var.initializer ? infer_expression(*var.initializer) : Type::primitive(TypeKind::Null);
        if (declared.kind != TypeKind::Unknown && !is_assignable(declared, init)) {
            diagnostic(var, "Cannot assign " + type_to_string(init) + " to " + type_to_string(declared));
        }
        Symbol symbol;
        symbol.kind = SymbolKind::Variable;
        symbol.name = var.name;
        symbol.type = declared.kind == TypeKind::Unknown ? init : declared;
        symbol.immutable = var.immutable;
        if (!result_.symbols.declare(std::move(symbol))) {
            diagnostic(var, "Duplicate local symbol: " + var.name);
        }
    }

    void analyze_function(const FunctionDeclaration& fn,
                          const std::string& symbol_name,
                          const std::string& self_type = "") {
        const Symbol* fn_symbol = result_.symbols.resolve_global(symbol_name);
        current_return_type_ = fn_symbol == nullptr ? Type::any() : fn_symbol->type;
        in_function_++;
        result_.symbols.push_scope();
        if (!self_type.empty()) {
            Symbol self;
            self.kind = SymbolKind::Variable;
            self.name = "self";
            self.type = Type::struct_type(self_type);
            self.immutable = true;
            result_.symbols.declare(std::move(self));
        }
        for (const Parameter& parameter : fn.parameters) {
            Symbol symbol;
            symbol.kind = SymbolKind::Variable;
            symbol.name = parameter.name;
            symbol.type = parameter.type ? type_from_ref(*parameter.type) : Type::any();
            symbol.immutable = true;
            if (!result_.symbols.declare(std::move(symbol))) {
                SemanticDiagnostic diag;
                diag.message = "Duplicate parameter: " + parameter.name;
                diag.range = parameter.range;
                result_.diagnostics.push_back(std::move(diag));
            }
        }
        if (fn.body) {
            for (const auto& statement : fn.body->statements) {
                analyze_statement(*statement);
            }
        }
        result_.symbols.pop_scope();
        in_function_--;
        current_return_type_ = Type::void_type();
    }

    void analyze_namespace(const NamespaceDeclaration& ns, const std::string& prefix) {
        const std::string ns_name = qualified_name(prefix, ns.name);
        for (const auto& declaration : ns.declarations) {
            if (auto* fn = dynamic_cast<FunctionDeclaration*>(declaration.get())) {
                analyze_function(*fn, qualified_name(ns_name, fn->name));
            } else if (auto* var = dynamic_cast<VariableDeclaration*>(declaration.get())) {
                if (var->initializer) {
                    infer_expression(*var->initializer);
                }
            } else if (auto* nested = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                analyze_namespace(*nested, ns_name);
            }
        }
    }

    void analyze_interface(const InterfaceDeclaration& iface) {
        std::unordered_set<std::string> methods;
        for (const auto& method : iface.methods) {
            if (!methods.insert(method->name).second) {
                diagnostic(*method, "Duplicate method in interface " + iface.name + ": " + method->name);
            }
        }
    }

    void analyze_return(const ReturnStatement& ret) {
        if (in_function_ == 0) {
            diagnostic(ret, "`ret` is only valid inside a function");
        }
        Type value = ret.value ? infer_expression(*ret.value) : Type::void_type();
        if (current_return_type_.kind != TypeKind::Any && current_return_type_.kind != TypeKind::Unknown &&
            !is_assignable(current_return_type_, value)) {
            diagnostic(ret, "Cannot return " + type_to_string(value) + " from function returning " +
                            type_to_string(current_return_type_));
        }
    }

    void analyze_for_in(const ForInStatement& for_in) {
        if (for_in.iterable) {
            infer_expression(*for_in.iterable);
        }
        loop_depth_++;
        result_.symbols.push_scope();
        Symbol binding;
        binding.kind = SymbolKind::Variable;
        binding.name = for_in.binding;
        binding.type = Type::any();
        result_.symbols.declare(std::move(binding));
        if (for_in.body) {
            for (const auto& statement : for_in.body->statements) {
                analyze_statement(*statement);
            }
        }
        result_.symbols.pop_scope();
        loop_depth_--;
    }

    void analyze_if(const IfStatement& stmt) {
        if (stmt.condition) {
            infer_expression(*stmt.condition);
        }
        if (stmt.then_branch) {
            analyze_block(*stmt.then_branch);
        }
        if (stmt.else_branch) {
            analyze_block(*stmt.else_branch);
        }
    }

    void analyze_while(const WhileStatement& stmt) {
        if (stmt.condition) {
            infer_expression(*stmt.condition);
        }
        loop_depth_++;
        if (stmt.body) {
            analyze_block(*stmt.body);
        }
        loop_depth_--;
    }

    void analyze_try(const TryStatement& stmt) {
        if (stmt.body) {
            analyze_block(*stmt.body);
        }
        if (stmt.catch_body) {
            result_.symbols.push_scope();
            if (!stmt.catch_binding.empty()) {
                Symbol error;
                error.kind = SymbolKind::Variable;
                error.name = stmt.catch_binding;
                error.type = Type::error();
                result_.symbols.declare(std::move(error));
            }
            for (const auto& statement : stmt.catch_body->statements) {
                analyze_statement(*statement);
            }
            result_.symbols.pop_scope();
        }
        if (stmt.finally_body) {
            analyze_block(*stmt.finally_body);
        }
    }

    Type infer_expression(const Expression& expr) {
        if (auto* ident = dynamic_cast<const IdentifierExpression*>(&expr)) {
            const Symbol* symbol = result_.symbols.resolve(ident->name);
            if (symbol == nullptr) {
                diagnostic(*ident, "Unknown identifier: " + ident->name);
                return Type::unknown();
            }
            return symbol->type;
        }
        if (auto* lit = dynamic_cast<const LiteralExpression*>(&expr)) {
            switch (lit->token.kind) {
                case TokenKind::Integer: return Type::primitive(TypeKind::Integer);
                case TokenKind::Float: return Type::primitive(TypeKind::Float);
                case TokenKind::String: return Type::primitive(TypeKind::String);
                case TokenKind::KeywordTrue:
                case TokenKind::KeywordFalse:
                    return Type::primitive(TypeKind::Boolean);
                case TokenKind::KeywordNull:
                    return Type::primitive(TypeKind::Null);
                default:
                    return Type::unknown();
            }
        }
        if (auto* unary = dynamic_cast<const UnaryExpression*>(&expr)) {
            Type operand = unary->operand ? infer_expression(*unary->operand) : Type::unknown();
            return unary->op.kind == TokenKind::Bang ? Type::primitive(TypeKind::Boolean) : operand;
        }
        if (auto* binary = dynamic_cast<const BinaryExpression*>(&expr)) {
            Type lhs = binary->left ? infer_expression(*binary->left) : Type::unknown();
            Type rhs = binary->right ? infer_expression(*binary->right) : Type::unknown();
            switch (binary->op.kind) {
                case TokenKind::EqualEqual:
                case TokenKind::BangEqual:
                case TokenKind::LeftAngle:
                case TokenKind::RightAngle:
                case TokenKind::LessEqual:
                case TokenKind::GreaterEqual:
                case TokenKind::AndAnd:
                case TokenKind::OrOr:
                    return Type::primitive(TypeKind::Boolean);
                case TokenKind::Plus:
                    if (lhs.kind == TypeKind::String || rhs.kind == TypeKind::String) {
                        return Type::primitive(TypeKind::String);
                    }
                    return common_numeric_type(lhs, rhs);
                default:
                    return common_numeric_type(lhs, rhs);
            }
        }
        if (auto* assignment = dynamic_cast<const AssignmentExpression*>(&expr)) {
            Type value = assignment->value ? infer_expression(*assignment->value) : Type::unknown();
            if (auto* target = dynamic_cast<IdentifierExpression*>(assignment->target.get())) {
                Symbol* symbol = result_.symbols.resolve(target->name);
                if (symbol == nullptr) {
                    diagnostic(*target, "Unknown assignment target: " + target->name);
                } else {
                    if (symbol->immutable) {
                        diagnostic(*target, "Cannot assign to immutable binding: " + target->name);
                    }
                    if (!is_assignable(symbol->type, value)) {
                        diagnostic(*assignment, "Cannot assign " + type_to_string(value) + " to " +
                                                type_to_string(symbol->type));
                    }
                    return symbol->type;
                }
            } else if (assignment->target) {
                infer_expression(*assignment->target);
            }
            return value;
        }
        if (auto* call = dynamic_cast<const CallExpression*>(&expr)) {
            return infer_call(*call);
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(&expr)) {
            return infer_member(*member);
        }
        if (auto* index = dynamic_cast<const IndexExpression*>(&expr)) {
            Type object = index->object ? infer_expression(*index->object) : Type::unknown();
            if (index->index) {
                infer_expression(*index->index);
            }
            if ((object.kind == TypeKind::List || object.kind == TypeKind::Set) && !object.arguments.empty()) {
                return object.arguments.front();
            }
            if (object.kind == TypeKind::Map && object.arguments.size() >= 2) {
                return object.arguments[1];
            }
            return Type::any();
        }
        if (auto* list = dynamic_cast<const ListExpression*>(&expr)) {
            Type element = Type::any();
            for (const auto& item : list->elements) {
                element = infer_expression(*item);
            }
            return Type::list(element);
        }
        if (auto* map = dynamic_cast<const MapExpression*>(&expr)) {
            Type value = Type::any();
            for (const MapEntry& entry : map->entries) {
                if (entry.key) {
                    infer_expression(*entry.key);
                }
                if (entry.value) {
                    value = infer_expression(*entry.value);
                }
            }
            return Type::map(Type::primitive(TypeKind::String), value);
        }
        if (auto* set = dynamic_cast<const SetExpression*>(&expr)) {
            Type element = Type::any();
            for (const auto& item : set->elements) {
                element = infer_expression(*item);
            }
            return Type::set(element);
        }
        if (auto* vec = dynamic_cast<const VectorExpression*>(&expr)) {
            for (const auto& item : vec->elements) {
                infer_expression(*item);
            }
            return Type::vector();
        }
        if (auto* mat = dynamic_cast<const MatrixExpression*>(&expr)) {
            for (const auto& row : mat->rows) {
                infer_expression(*row);
            }
            return Type::matrix();
        }
        if (auto* range = dynamic_cast<const RangeExpression*>(&expr)) {
            if (range->start) {
                infer_expression(*range->start);
            }
            if (range->end) {
                infer_expression(*range->end);
            }
            if (range->step) {
                infer_expression(*range->step);
            }
            return Type::list(Type::primitive(TypeKind::Integer));
        }
        return Type::unknown();
    }

    Type infer_call(const CallExpression& call) {
        std::string callee = dotted_name(call.callee.get());
        for (const auto& arg : call.arguments) {
            if (arg.value) {
                infer_expression(*arg.value);
            }
        }
        if (callee == "bytecode" || callee == "bytecodeVoid") {
            return callee == "bytecode" ? Type::any() : Type::void_type();
        }
        if (is_io_callable(callee)) {
            return io_call_type(callee);
        }
        if (callee == "System.out.print" || callee == "System.out.printLn") {
            return Type::void_type();
        }
        const Symbol* symbol = resolve_call_symbol(callee, call);
        if (symbol == nullptr) {
            if (auto* member = dynamic_cast<const MemberExpression*>(call.callee.get())) {
                Type object_type = member->object ? infer_expression(*member->object) : Type::unknown();
                if (object_type.kind == TypeKind::Struct) {
                    const Symbol* method = result_.symbols.resolve_global(object_type.name + "." + member->member);
                    if (method != nullptr && method->kind == SymbolKind::Function) {
                        return method->type;
                    }
                }
            }
            if (const BytecodeOpInfo* bytecode = find_bytecode_callable(callee)) {
                return bytecode->arity.has_value() && *bytecode->arity == call.arguments.size()
                           ? Type::void_type()
                           : Type::any();
            }
            diagnostic(call, "Unknown function or callable: " + callee);
            return Type::unknown();
        }
        if (symbol->kind == SymbolKind::Struct) {
            return Type::struct_type(symbol->name);
        }
        if (symbol->kind == SymbolKind::Interface) {
            return Type{TypeKind::Interface, symbol->name};
        }
        if (symbol->kind != SymbolKind::Function) {
            diagnostic(call, "Symbol is not callable: " + callee);
            return Type::unknown();
        }
        return symbol->type;
    }

    const Symbol* resolve_call_symbol(const std::string& callee, const CallExpression& call) {
        auto overload_it = result_.function_overloads.find(callee);
        if (overload_it == result_.function_overloads.end()) {
            return result_.symbols.resolve_global(callee);
        }
        const Symbol* fallback = nullptr;
        const Symbol* best = nullptr;
        int best_score = 1000000;
        for (const Symbol& overload : overload_it->second) {
            if (auto score = call_match_score(overload, call); score.has_value() && *score < best_score) {
                best = &overload;
                best_score = *score;
            }
            if (fallback == nullptr) {
                fallback = &overload;
            }
        }
        if (best != nullptr) {
            return best;
        }
        diagnostic(call, "No overload of " + callee + " matches the provided arguments");
        return fallback;
    }

    std::optional<int> call_match_score(const Symbol& symbol, const CallExpression& call) const {
        std::size_t positional_count = 0;
        std::unordered_set<std::string> keywords;
        for (const CallArgument& arg : call.arguments) {
            if (arg.name.empty()) {
                positional_count++;
            } else if (!keywords.insert(arg.name).second) {
                return std::nullopt;
            }
        }

        std::size_t positional_seen = 0;
        int score = 0;
        for (const ParameterSymbol& parameter : symbol.parameters) {
            if (parameter.name == "self") {
                continue;
            }
            if (parameter.keyword_only) {
                if (!keywords.contains(parameter.name) && !parameter.has_default) {
                    return std::nullopt;
                }
                if (!keywords.contains(parameter.name) && parameter.has_default) {
                    score += 10;
                } else if (keywords.contains(parameter.name) && parameter.has_default) {
                    score += 1;
                }
                continue;
            }
            if (positional_seen < positional_count) {
                positional_seen++;
                if (parameter.has_default) {
                    score += 1;
                }
                continue;
            }
            if (keywords.contains(parameter.name)) {
                if (parameter.has_default) {
                    score += 1;
                }
                continue;
            }
            if (!parameter.has_default) {
                return std::nullopt;
            }
            score += 10;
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

    Type infer_member(const MemberExpression& member) {
        const std::string name = dotted_name(&member);
        if (const Symbol* symbol = result_.symbols.resolve_global(name)) {
            return symbol->type;
        }
        Type object_type = member.object ? infer_expression(*member.object) : Type::unknown();
        if (object_type.kind == TypeKind::Any) {
            return Type::any();
        }
        if (object_type.kind != TypeKind::Struct) {
            return Type::unknown();
        }
        const Symbol* st = result_.symbols.resolve_global(object_type.name);
        if (st == nullptr || st->kind != SymbolKind::Struct) {
            return Type::unknown();
        }
        for (const StructFieldSymbol& field : st->fields) {
            if (field.name == member.member) {
                return field.type;
            }
        }
        diagnostic(member, "Unknown field " + member.member + " on struct " + object_type.name);
        return Type::unknown();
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

    SemanticResult result_;
    std::unordered_map<std::string, std::size_t> overload_counts_;
    int in_function_ = 0;
    Type current_return_type_ = Type::void_type();
    int loop_depth_ = 0;
};

} // namespace

SemanticResult analyze_semantics(const Program& program) {
    return SemanticAnalyzer().analyze(program);
}

} // namespace axiom
