#include "semantic.hpp"

#include "bytecode_ops.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <unordered_set>
#include <utility>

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

std::string module_member_suffix(const std::string& dotted) {
    const std::size_t dot = dotted.find('.');
    return dot == std::string::npos ? "" : dotted.substr(dot + 1);
}

std::string first_path_segment(const std::string& dotted) {
    const std::size_t dot = dotted.find('.');
    return dot == std::string::npos ? dotted : dotted.substr(0, dot);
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

std::optional<std::string> extension_namespace_for_type(const Type& type) {
    switch (type.kind) {
        case TypeKind::Integer: return std::string("Int");
        case TypeKind::Float: return std::string("Float");
        case TypeKind::Boolean: return std::string("Bool");
        case TypeKind::String: return std::string("String");
        case TypeKind::List: return std::string("List");
        case TypeKind::Map: return std::string("Map");
        case TypeKind::Set: return std::string("Set");
        case TypeKind::Vector: return std::string("Vector");
        case TypeKind::Matrix: return std::string("Matrix");
        case TypeKind::Error: return std::string("Error");
        default: return std::nullopt;
    }
}

bool has_decorator(const std::vector<Decorator>& decorators, const std::string& name) {
    for (const Decorator& decorator : decorators) {
        if (decorator.name == name) {
            return true;
        }
    }
    return false;
}

bool is_known_decorator(const std::string& name) {
    return name == "escaping" ||
           name == "method" ||
           name == "staticmethod" ||
           name == "property" ||
           name == "inline" ||
           name == "noinline" ||
           name == "deprecated";
}

bool can_call_without_arguments(const Symbol& symbol) {
    for (const ParameterSymbol& parameter : symbol.parameters) {
        if (parameter.name == "self") {
            continue;
        }
        if (!parameter.has_default) {
            return false;
        }
    }
    return true;
}

std::string upper_ascii(std::string value) {
    std::ranges::transform(value, value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::toupper(ch));
    });
    return value;
}

const LiteralExpression* string_literal(const Expression* expr) {
    auto* literal = dynamic_cast<const LiteralExpression*>(expr);
    if (literal != nullptr && literal->token.kind == TokenKind::String) {
        return literal;
    }
    return nullptr;
}

bool is_mutating_extension_method(TypeKind kind, const std::string& method) {
    switch (kind) {
        case TypeKind::List:
            return method == "push" || method == "pop" || method == "fill" ||
                   method == "insert" || method == "erase" || method == "clear" ||
                   method == "reverse" || method == "sort" || method == "set";
        case TypeKind::Map:
            return method == "set" || method == "delete";
        case TypeKind::Set:
            return method == "add" || method == "delete";
        case TypeKind::Vector:
            return method == "push" || method == "set";
        case TypeKind::Matrix:
            return method == "set";
        default:
            return false;
    }
}

std::vector<std::size_t> mutating_bytecode_operand_indices(const std::string& opcode,
                                                           bool force_void,
                                                           std::size_t operand_count) {
    if (opcode == "LIST_POP") {
        if (force_void || operand_count == 2) {
            return {1};
        }
        return operand_count == 1 ? std::vector<std::size_t>{0} : std::vector<std::size_t>{};
    }
    if (opcode == "CLAMP" || opcode == "VEC_LERP") {
        return operand_count > 0 ? std::vector<std::size_t>{0} : std::vector<std::size_t>{};
    }
    if (opcode == "LIST_PUSH" || opcode == "LIST_FILL" || opcode == "LIST_INSERT" ||
        opcode == "LIST_ERASE" || opcode == "LIST_CLEAR" || opcode == "LIST_SORT" ||
        opcode == "LIST_REVERSE" || opcode == "LIST_SET" || opcode == "MAP_SET" ||
        opcode == "MAP_DELETE" || opcode == "SET_ADD" || opcode == "SET_DELETE" ||
        opcode == "VEC_PUSH" || opcode == "VEC_SET" || opcode == "MAT_SET") {
        return operand_count > 0 ? std::vector<std::size_t>{0} : std::vector<std::size_t>{};
    }
    return {};
}

class SemanticAnalyzer {
public:
    SemanticResult analyze(const Program& program) {
        collect_explicit_exports(program);
        declare_builtins();
        collect_type_aliases(program);
        collect_globals(program);
        validate_exports();
        validate_type_references(program);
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
            if (dynamic_cast<TypeAliasDeclaration*>(declaration.get())) {
                continue;
            }
            if (dynamic_cast<ExportDeclaration*>(declaration.get())) {
                continue;
            }
            if (!dynamic_cast<UseDeclaration*>(declaration.get())) {
                module_allowed = false;
            }
            analyze_statement(*declaration);
        }
        dedupe_diagnostics();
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

    void collect_explicit_exports(const Program& program) {
        for (const auto& declaration : program.declarations) {
            auto* exported = dynamic_cast<ExportDeclaration*>(declaration.get());
            if (exported != nullptr) {
                if (!explicit_exports_.insert(exported->symbol).second) {
                    diagnostic(*exported, "Duplicate export: " + exported->symbol);
                } else {
                    export_ranges_[exported->symbol] = exported->range;
                }
            } else {
                std::string name = exportable_declaration_name(*declaration);
                if (!name.empty()) {
                    exportable_symbols_.insert(std::move(name));
                }
            }
        }
    }

    std::string exportable_declaration_name(const Statement& statement) const {
        if (auto* alias = dynamic_cast<const TypeAliasDeclaration*>(&statement)) {
            return alias->name;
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
        if (auto* ns = dynamic_cast<const NamespaceDeclaration*>(&statement)) {
            return ns->name;
        }
        if (auto* var = dynamic_cast<const VariableDeclaration*>(&statement)) {
            return var->name;
        }
        return "";
    }

    void collect_type_aliases(const Program& program) {
        for (const auto& declaration : program.declarations) {
            auto* alias = dynamic_cast<TypeAliasDeclaration*>(declaration.get());
            if (alias == nullptr) {
                continue;
            }
            if (!type_alias_declarations_.emplace(alias->name, alias).second) {
                diagnostic(*alias, "Duplicate type alias: " + alias->name);
                continue;
            }
            Symbol symbol;
            symbol.kind = SymbolKind::TypeAlias;
            symbol.name = alias->name;
            symbol.type = Type::any();
            symbol.exported = explicit_exports_.contains(alias->name);
            if (!result_.symbols.declare(std::move(symbol))) {
                diagnostic(*alias, "Duplicate global symbol: " + alias->name);
            }
        }

        for (const auto& [name, alias] : type_alias_declarations_) {
            std::unordered_set<std::string> active;
            result_.type_aliases[name] = resolve_alias(name, active);
        }
    }

    Type resolve_alias(const std::string& name, std::unordered_set<std::string>& active) {
        auto it = type_alias_declarations_.find(name);
        if (it == type_alias_declarations_.end()) {
            return Type::struct_type(name);
        }
        if (!active.insert(name).second) {
            diagnostic(*it->second, "Recursive type alias detected: " + name);
            return Type::unknown();
        }
        Type resolved = resolve_type_ref(it->second->target, false, &active);
        active.erase(name);
        return resolved;
    }

    Type resolve_type_ref(const TypeRef& ref,
                          bool validate_unknown = true,
                          std::unordered_set<std::string>* active_aliases = nullptr) {
        auto alias_it = type_alias_declarations_.find(ref.name);
        if (alias_it != type_alias_declarations_.end()) {
            std::unordered_set<std::string> local_active;
            std::unordered_set<std::string>& active = active_aliases == nullptr ? local_active : *active_aliases;
            Type aliased = resolve_alias(ref.name, active);
            aliased.optional = aliased.optional || ref.optional;
            return aliased;
        }

        Type resolved = type_from_ref(ref);
        if (resolved.kind == TypeKind::List && !ref.generic_arguments.empty()) {
            resolved.arguments.clear();
            resolved.arguments.push_back(resolve_type_ref(ref.generic_arguments.front(), validate_unknown, active_aliases));
        } else if (resolved.kind == TypeKind::Map) {
            resolved.arguments.clear();
            if (ref.generic_arguments.empty()) {
                resolved.arguments.push_back(Type::primitive(TypeKind::String));
                resolved.arguments.push_back(Type::any());
            } else {
                resolved.arguments.push_back(resolve_type_ref(ref.generic_arguments.front(), validate_unknown, active_aliases));
                resolved.arguments.push_back(ref.generic_arguments.size() < 2
                                                ? Type::any()
                                                : resolve_type_ref(ref.generic_arguments[1], validate_unknown, active_aliases));
            }
        } else if (resolved.kind == TypeKind::Set && !ref.generic_arguments.empty()) {
            resolved.arguments.clear();
            resolved.arguments.push_back(resolve_type_ref(ref.generic_arguments.front(), validate_unknown, active_aliases));
        }

        if (resolved.kind == TypeKind::Struct) {
            const Symbol* type_symbol = result_.symbols.resolve_global(ref.name);
            if (type_symbol != nullptr && type_symbol->kind == SymbolKind::Interface) {
                resolved.kind = TypeKind::Interface;
                resolved.name = ref.name;
            } else if (validate_unknown &&
                       (type_symbol == nullptr ||
                        (type_symbol->kind != SymbolKind::Struct && type_symbol->kind != SymbolKind::Interface))) {
                diagnostic_type(ref, "Unknown type: " + ref.name);
                return Type::unknown();
            }
        }
        if (validate_unknown && !ref.generic_arguments.empty() &&
            resolved.kind != TypeKind::List && resolved.kind != TypeKind::Map && resolved.kind != TypeKind::Set) {
            diagnostic_type(ref, "Type " + ref.name + " does not accept generic arguments");
        }
        return resolved;
    }

    void diagnostic_type(const TypeRef& ref, std::string message) {
        SemanticDiagnostic diag;
        diag.message = std::move(message);
        diag.range = ref.range;
        result_.diagnostics.push_back(std::move(diag));
    }

    void diagnostic_decorator(const Decorator& decorator, std::string message) {
        SemanticDiagnostic diag;
        diag.message = std::move(message);
        diag.range = decorator.range;
        result_.diagnostics.push_back(std::move(diag));
    }

    void validate_decorators(const std::vector<Decorator>& decorators,
                             const std::string& target,
                             bool is_struct_method = false,
                             bool is_namespace_member = false) {
        std::unordered_set<std::string> seen;
        for (const Decorator& decorator : decorators) {
            if (!seen.insert(decorator.name).second) {
                diagnostic_decorator(decorator, "Duplicate decorator @" + decorator.name);
            }
            if (!is_known_decorator(decorator.name)) {
                diagnostic_decorator(decorator, "Unknown decorator @" + decorator.name);
                continue;
            }
            if (decorator.name == "method") {
                if (!is_struct_method) {
                    diagnostic_decorator(decorator, "@method is only valid on struct methods");
                }
                continue;
            }
            if (decorator.name == "staticmethod") {
                if (!is_struct_method) {
                    diagnostic_decorator(decorator, "@staticmethod is only valid on struct methods");
                }
                continue;
            }
            if (decorator.name == "property") {
                if (!is_struct_method && !is_namespace_member) {
                    diagnostic_decorator(decorator, "@property is only valid on struct methods or namespace extension methods");
                }
                continue;
            }
            if (decorator.name == "escaping") {
                if (target != "function" || is_struct_method) {
                    diagnostic_decorator(decorator, "@escaping is only valid on non-method functions");
                }
                continue;
            }
            if (decorator.name == "inline" || decorator.name == "noinline") {
                if (target != "function") {
                    diagnostic_decorator(decorator, "@" + decorator.name + " is only valid on functions");
                }
                continue;
            }
            if (decorator.name == "deprecated") {
                continue;
            }
        }
    }

    void validate_type_references(const Program& program) {
        for (const auto& declaration : program.declarations) {
            validate_statement_types(*declaration, true);
        }
    }

    void validate_statement_types(const Statement& statement, bool top_level) {
        if (auto* module = dynamic_cast<const ModuleDeclaration*>(&statement)) {
            validate_decorators(module->decorators, "module");
        } else if (auto* exported = dynamic_cast<const ExportDeclaration*>(&statement)) {
            if (!top_level) {
                diagnostic(*exported, "`export` is only valid at the top level");
            }
        } else if (auto* alias = dynamic_cast<const TypeAliasDeclaration*>(&statement)) {
            validate_decorators(alias->decorators, "typealias");
            if (!top_level) {
                diagnostic(*alias, "`typealias` is only valid at the top level");
            }
            resolve_type_ref(alias->target);
        } else if (auto* var = dynamic_cast<const VariableDeclaration*>(&statement)) {
            validate_decorators(var->decorators, "variable");
            if (var->type) {
                resolve_type_ref(*var->type);
            }
        } else if (auto* fn = dynamic_cast<const FunctionDeclaration*>(&statement)) {
            validate_function_signature(*fn);
        } else if (auto* st = dynamic_cast<const StructDeclaration*>(&statement)) {
            validate_decorators(st->decorators, "struct");
            validate_struct_signature(*st);
        } else if (auto* iface = dynamic_cast<const InterfaceDeclaration*>(&statement)) {
            validate_decorators(iface->decorators, "interface");
            validate_interface_signature(*iface);
        } else if (auto* ns = dynamic_cast<const NamespaceDeclaration*>(&statement)) {
            validate_decorators(ns->decorators, "namespace");
            validate_namespace_signature(*ns);
        } else if (auto* block = dynamic_cast<const BlockStatement*>(&statement)) {
            for (const auto& child : block->statements) {
                validate_statement_types(*child, false);
            }
        }
    }

    void validate_function_signature(const FunctionDeclaration& fn,
                                     bool is_struct_method = false,
                                     bool is_static_struct_method = false,
                                     bool is_namespace_member = false) {
        validate_decorators(fn.decorators, "function", is_struct_method, is_namespace_member);
        const bool has_property = has_decorator(fn.decorators, "property");
        if (is_struct_method) {
            const bool has_method = has_decorator(fn.decorators, "method");
            const bool has_staticmethod = has_decorator(fn.decorators, "staticmethod");
            if (is_static_struct_method) {
                if (!has_staticmethod) {
                    diagnostic(fn, "Static struct method `" + fn.name + "` must be annotated with @staticmethod");
                }
                if (has_method) {
                    diagnostic(fn, "Static struct method `" + fn.name + "` cannot use @method; use @staticmethod");
                }
                if (has_property) {
                    diagnostic(fn, "@property is not valid on static struct method `" + fn.name + "`");
                }
            } else {
                if (!has_method && !has_property) {
                    diagnostic(fn, "Struct method `" + fn.name + "` must be annotated with @method or @property");
                }
                if (has_staticmethod) {
                    diagnostic(fn, "@staticmethod is only valid on static struct methods");
                }
            }
        } else if (has_property && !is_namespace_member) {
            diagnostic(fn, "@property is only valid on struct methods or namespace extension methods");
        }
        if (has_property) {
            if (is_struct_method && !fn.parameters.empty()) {
                diagnostic(fn, "@property method `" + fn.name + "` cannot take parameters");
            }
            if (is_namespace_member && fn.parameters.size() != 1) {
                diagnostic(fn, "Namespace @property extension `" + fn.name + "` must take exactly one receiver parameter");
            }
            if (!fn.return_type.has_value()) {
                diagnostic(fn, "@property method `" + fn.name + "` must declare a return type");
            }
        }
        bool saw_positional_default = false;
        std::unordered_set<std::string> parameter_names;
        for (const Parameter& parameter : fn.parameters) {
            if (!parameter_names.insert(parameter.name).second) {
                SemanticDiagnostic diag;
                diag.message = "Duplicate parameter: " + parameter.name;
                diag.range = parameter.range;
                result_.diagnostics.push_back(std::move(diag));
            }
            Type parameter_type = parameter.type ? resolve_type_ref(*parameter.type) : Type::any();
            if (!parameter.keyword_only) {
                if (!parameter.default_value && saw_positional_default) {
                    SemanticDiagnostic diag;
                    diag.message = "Required positional parameter `" + parameter.name +
                                   "` cannot follow a positional parameter with a default value";
                    diag.range = parameter.range;
                    result_.diagnostics.push_back(std::move(diag));
                }
                saw_positional_default = saw_positional_default || parameter.default_value != nullptr;
            }
            if (parameter.default_value) {
                Type default_type = infer_expression(*parameter.default_value);
                if (!is_assignable(parameter_type, default_type)) {
                    SemanticDiagnostic diag;
                    diag.message = "Default value for parameter `" + parameter.name + "` has type " +
                                   type_to_string(default_type) + ", expected " + type_to_string(parameter_type);
                    diag.range = parameter.range;
                    result_.diagnostics.push_back(std::move(diag));
                }
            }
        }
        if (fn.return_type) {
            resolve_type_ref(*fn.return_type);
        }
        if (has_decorator(fn.decorators, "escaping")) {
            Symbol candidate;
            candidate.name = fn.name;
            for (const Parameter& parameter : fn.parameters) {
                candidate.parameters.push_back(ParameterSymbol{
                    parameter.name,
                    parameter.type ? resolve_type_ref(*parameter.type, false) : Type::any(),
                    parameter.default_value != nullptr,
                    parameter.keyword_only,
                });
            }
            if (!can_call_without_arguments(candidate)) {
                diagnostic(fn, "@escaping function `" + fn.name + "` must be callable with no arguments");
            }
        }
    }

    void validate_struct_signature(const StructDeclaration& st) {
        if (st.parent) {
            Type parent = resolve_type_ref(*st.parent);
            if (parent.kind != TypeKind::Struct) {
                diagnostic_type(*st.parent, "Struct " + st.name + " can only extend another struct");
            }
        }

        for (const TypeRef& interface_ref : st.interfaces) {
            Type iface = resolve_type_ref(interface_ref);
            if (iface.kind != TypeKind::Interface) {
                diagnostic_type(interface_ref, "Struct " + st.name + " can only implement interfaces");
            }
        }

        std::unordered_set<std::string> methods;
        for (const auto& method : st.methods) {
            if (!method->function) {
                continue;
            }
            if (!methods.insert(method->function->name).second) {
                diagnostic(*method, "Duplicate method in struct " + st.name + ": " + method->function->name);
            }
            validate_function_signature(*method->function, true, method->is_static);
        }

        for (const auto& field : st.fields) {
            Type field_type = field->type ? resolve_type_ref(*field->type) : Type::any();
            if (field->default_value) {
                Type default_type = infer_expression(*field->default_value);
                if (!is_assignable(field_type, default_type)) {
                    diagnostic(*field, "Default value for field `" + field->name + "` has type " +
                                       type_to_string(default_type) + ", expected " + type_to_string(field_type));
                }
            }
        }

        for (const TypeRef& interface_ref : st.interfaces) {
            const Symbol* iface = result_.symbols.resolve_global(interface_ref.name);
            if (iface == nullptr || iface->kind != SymbolKind::Interface) {
                continue;
            }
            for (const StructFieldSymbol& required : iface->fields) {
                bool implemented = false;
                for (const auto& method : st.methods) {
                    if (method->function && method->function->name == required.name) {
                        implemented = true;
                        break;
                    }
                }
                if (!implemented) {
                    diagnostic(st, "Struct " + st.name + " implements " + interface_ref.name +
                                   " but is missing method `" + required.name + "`");
                }
            }
        }
    }

    void validate_interface_signature(const InterfaceDeclaration& iface) {
        std::unordered_set<std::string> methods;
        for (const auto& method : iface.methods) {
            if (!methods.insert(method->name).second) {
                diagnostic(*method, "Duplicate method in interface " + iface.name + ": " + method->name);
            }
            for (const Parameter& parameter : method->parameters) {
                if (parameter.type) {
                    resolve_type_ref(*parameter.type);
                }
            }
            if (method->return_type) {
                resolve_type_ref(*method->return_type);
            }
        }
    }

    void validate_namespace_signature(const NamespaceDeclaration& ns) {
        for (const auto& declaration : ns.declarations) {
            if (auto* fn = dynamic_cast<const FunctionDeclaration*>(declaration.get())) {
                validate_function_signature(*fn, false, false, true);
            } else if (auto* var = dynamic_cast<const VariableDeclaration*>(declaration.get())) {
                validate_decorators(var->decorators, "variable");
                if (var->type) {
                    resolve_type_ref(*var->type);
                }
            } else if (auto* nested = dynamic_cast<const NamespaceDeclaration*>(declaration.get())) {
                validate_decorators(nested->decorators, "namespace");
                validate_namespace_signature(*nested);
            } else {
                diagnostic(*declaration, "Namespaces can only contain functions, variables, and nested namespaces");
            }
        }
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
                symbol.exported = explicit_exports_.contains(iface->name);
                for (const auto& method : iface->methods) {
                    symbol.fields.push_back(StructFieldSymbol{
                        method->name,
                        method->return_type ? resolve_type_ref(*method->return_type, false) : Type::any(),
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
                symbol.exported = explicit_exports_.contains(st->name);
                std::unordered_set<std::string> fields;
                for (const auto& field : st->fields) {
                    if (!fields.insert(field->name).second) {
                        diagnostic(*field, "Duplicate field in struct " + st->name + ": " + field->name);
                    }
                    symbol.fields.push_back(StructFieldSymbol{
                        field->name,
                        field->type ? resolve_type_ref(*field->type, false) : Type::any(),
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

    void validate_exports() {
        for (const std::string& name : explicit_exports_) {
            if (exportable_symbols_.contains(name) || result_.function_overloads.contains(name)) {
                continue;
            }
            const Symbol* symbol = result_.symbols.resolve_global(name);
            if (symbol != nullptr &&
                (symbol->kind == SymbolKind::Function ||
                 symbol->kind == SymbolKind::Struct ||
                 symbol->kind == SymbolKind::Interface ||
                 symbol->kind == SymbolKind::Namespace ||
                 symbol->kind == SymbolKind::TypeAlias ||
                 symbol->kind == SymbolKind::Variable)) {
                continue;
            }
            SemanticDiagnostic diag;
            diag.message = "Cannot export unknown symbol: " + name;
            if (auto range = export_ranges_.find(name); range != export_ranges_.end()) {
                diag.range = range->second;
            }
            result_.diagnostics.push_back(std::move(diag));
        }
    }

    void collect_function_symbol(const FunctionDeclaration& fn,
                                 const std::string& source_name,
                                 const std::string& emitted_name) {
        Symbol symbol;
        symbol.kind = SymbolKind::Function;
        symbol.name = source_name;
        symbol.emitted_name = unique_emitted_name(source_name, emitted_name);
        symbol.type = fn.return_type ? resolve_type_ref(*fn.return_type, false) : Type::any();
        symbol.property_method = has_decorator(fn.decorators, "property");
        symbol.escaping = has_decorator(fn.decorators, "escaping");
        symbol.exported = explicit_exports_.contains(source_name);
        for (const Parameter& parameter : fn.parameters) {
            symbol.parameters.push_back(ParameterSymbol{
                parameter.name,
                parameter.type ? resolve_type_ref(*parameter.type, false) : Type::any(),
                parameter.default_value != nullptr,
                parameter.keyword_only,
            });
        }
        result_.function_overloads[source_name].push_back(symbol);
        if (symbol.exported) {
            result_.exports.insert(symbol.emitted_name);
        }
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
        method_symbol.type = method.function->return_type ? resolve_type_ref(*method.function->return_type, false) : Type::any();
        method_symbol.static_method = method.is_static;
        method_symbol.property_method = has_decorator(method.function->decorators, "property");
        method_symbol.escaping = false;
        method_symbol.exported = false;
        if (!method.is_static) {
            method_symbol.parameters.push_back(ParameterSymbol{"self", Type::struct_type(st.name), false, false});
        }
        for (const Parameter& parameter : method.function->parameters) {
            method_symbol.parameters.push_back(ParameterSymbol{
                parameter.name,
                parameter.type ? resolve_type_ref(*parameter.type, false) : Type::any(),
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
        ns_symbol.exported = explicit_exports_.contains(ns_name);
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
                symbol.type = var->type ? resolve_type_ref(*var->type, false) : Type::any();
                symbol.immutable = true;
                symbol.exported = explicit_exports_.contains(symbol.name);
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
            if (use->source_resolved) {
                result_.source_modules.insert(use->module);
            } else if (is_bytecode_category(use->module)) {
                result_.imports.insert(use->module);
            } else {
                result_.module_imports.insert(use->module);
            }
        } else if (auto* module = dynamic_cast<const ModuleDeclaration*>(&statement)) {
            if (in_function_ > 0) {
                diagnostic(*module, "`module` is only valid at the top level");
            }
        } else if (auto* exported = dynamic_cast<const ExportDeclaration*>(&statement)) {
            if (in_function_ > 0) {
                diagnostic(*exported, "`export` is only valid at the top level");
            }
        } else if (auto* alias = dynamic_cast<const TypeAliasDeclaration*>(&statement)) {
            diagnostic(*alias, "`typealias` is only valid at the top level");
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
        } else if (auto* do_while = dynamic_cast<const DoWhileStatement*>(&statement)) {
            analyze_do_while(*do_while);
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
        Type declared = var.type ? resolve_type_ref(*var.type) : Type::unknown();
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
            symbol.type = parameter.type ? resolve_type_ref(*parameter.type) : Type::any();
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
        if (for_in.else_branch) {
            analyze_block(*for_in.else_branch);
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
        if (stmt.else_branch) {
            analyze_block(*stmt.else_branch);
        }
    }

    void analyze_do_while(const DoWhileStatement& stmt) {
        loop_depth_++;
        if (stmt.body) {
            analyze_block(*stmt.body);
        }
        if (stmt.condition) {
            infer_expression(*stmt.condition);
        }
        loop_depth_--;
        if (stmt.else_branch) {
            analyze_block(*stmt.else_branch);
        }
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
            if (symbol->kind == SymbolKind::Function) {
                if (const Symbol* escaping = resolve_bare_escaping_function(ident->name)) {
                    return escaping->type;
                }
                diagnostic(*ident, "Function `" + ident->name +
                                   "` must be called with `()` unless it is marked @escaping");
                return Type::unknown();
            }
            if (symbol->kind != SymbolKind::Variable && symbol->kind != SymbolKind::Namespace) {
                diagnostic(*ident, "Symbol `" + ident->name + "` is not a value");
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
            } else if (auto* member = dynamic_cast<MemberExpression*>(assignment->target.get())) {
                Type object_type = member->object ? infer_expression(*member->object) : Type::unknown();
                if (object_type.kind == TypeKind::Struct) {
                    const Symbol* st = result_.symbols.resolve_global(object_type.name);
                    const StructFieldSymbol* field = nullptr;
                    if (st != nullptr) {
                        for (const StructFieldSymbol& candidate : st->fields) {
                            if (candidate.name == member->member) {
                                field = &candidate;
                                break;
                            }
                        }
                    }
                    if (field == nullptr) {
                        diagnostic(*member, "Unknown field " + member->member + " on struct " + object_type.name);
                    } else {
                        if (field->immutable) {
                            diagnostic(*member, "Cannot assign to immutable field `" + member->member +
                                                "` on struct " + object_type.name);
                        }
                        if (!is_assignable(field->type, value)) {
                            diagnostic(*assignment, "Cannot assign " + type_to_string(value) + " to field `" +
                                                    member->member + "` of type " + type_to_string(field->type));
                        }
                        return field->type;
                    }
                } else if (object_type.kind != TypeKind::Any && object_type.kind != TypeKind::Unknown) {
                    diagnostic(*member, "Cannot assign member `" + member->member + "` on " +
                                        type_to_string(object_type));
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
            if (list->elements.size() == 1 && dynamic_cast<const RangeExpression*>(list->elements.front().get()) != nullptr) {
                infer_expression(*list->elements.front());
                return Type::list(Type::primitive(TypeKind::Integer));
            }
            if (list->generator_iterable) {
                Type iterable = infer_expression(*list->generator_iterable);
                result_.symbols.push_scope();
                declare_generator_binding(list->generator_binding, iterable_element_type(iterable));
                if (!list->elements.empty()) {
                    element = infer_expression(*list->elements.front());
                }
                if (list->generator_filter) {
                    infer_expression(*list->generator_filter);
                }
                result_.symbols.pop_scope();
                return Type::list(element);
            }
            for (const auto& item : list->elements) {
                element = infer_expression(*item);
            }
            return Type::list(element);
        }
        if (auto* map = dynamic_cast<const MapExpression*>(&expr)) {
            Type value = Type::any();
            if (map->generator_iterable) {
                Type iterable = infer_expression(*map->generator_iterable);
                result_.symbols.push_scope();
                declare_generator_binding(map->generator_binding, iterable_element_type(iterable));
                if (!map->entries.empty()) {
                    const MapEntry& entry = map->entries.front();
                    if (entry.key) {
                        infer_expression(*entry.key);
                    }
                    if (entry.value) {
                        value = infer_expression(*entry.value);
                    }
                }
                if (map->generator_filter) {
                    infer_expression(*map->generator_filter);
                }
                result_.symbols.pop_scope();
                return Type::map(Type::primitive(TypeKind::String), value);
            }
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
            if (set->generator_iterable) {
                Type iterable = infer_expression(*set->generator_iterable);
                result_.symbols.push_scope();
                declare_generator_binding(set->generator_binding, iterable_element_type(iterable));
                if (!set->elements.empty()) {
                    element = infer_expression(*set->elements.front());
                }
                if (set->generator_filter) {
                    infer_expression(*set->generator_filter);
                }
                result_.symbols.pop_scope();
                return Type::set(element);
            }
            for (const auto& item : set->elements) {
                element = infer_expression(*item);
            }
            return Type::set(element);
        }
        if (auto* vec = dynamic_cast<const VectorExpression*>(&expr)) {
            if (vec->generator_iterable) {
                Type iterable = infer_expression(*vec->generator_iterable);
                result_.symbols.push_scope();
                declare_generator_binding(vec->generator_binding, iterable_element_type(iterable));
                if (!vec->elements.empty()) {
                    infer_expression(*vec->elements.front());
                }
                if (vec->generator_filter) {
                    infer_expression(*vec->generator_filter);
                }
                result_.symbols.pop_scope();
                return Type::vector();
            }
            for (const auto& item : vec->elements) {
                infer_expression(*item);
            }
            return Type::vector();
        }
        if (auto* mat = dynamic_cast<const MatrixExpression*>(&expr)) {
            if (mat->generator_iterable) {
                Type iterable = infer_expression(*mat->generator_iterable);
                result_.symbols.push_scope();
                declare_generator_binding(mat->generator_binding, iterable_element_type(iterable));
                if (!mat->rows.empty()) {
                    infer_expression(*mat->rows.front());
                }
                if (mat->generator_filter) {
                    infer_expression(*mat->generator_filter);
                }
                result_.symbols.pop_scope();
                return Type::matrix();
            }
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

    Type iterable_element_type(const Type& iterable) const {
        if ((iterable.kind == TypeKind::List || iterable.kind == TypeKind::Set) && !iterable.arguments.empty()) {
            return iterable.arguments.front();
        }
        if (iterable.kind == TypeKind::Map && iterable.arguments.size() >= 2) {
            return iterable.arguments[1];
        }
        if (iterable.kind == TypeKind::Vector || iterable.kind == TypeKind::Matrix) {
            return Type::primitive(TypeKind::Float);
        }
        return Type::any();
    }

    void declare_generator_binding(const std::string& name, Type type) {
        if (name.empty()) {
            return;
        }
        Symbol binding;
        binding.kind = SymbolKind::Variable;
        binding.name = name;
        binding.type = std::move(type);
        result_.symbols.declare(std::move(binding));
    }

    Type infer_call(const CallExpression& call) {
        std::string callee = dotted_name(call.callee.get());
        for (const auto& arg : call.arguments) {
            if (arg.value) {
                infer_expression(*arg.value);
            }
        }
        if (callee == "bytecode" || callee == "bytecodeVoid") {
            validate_bytecode_intrinsic_call(call, callee == "bytecodeVoid");
            return callee == "bytecode" ? Type::any() : Type::void_type();
        }
        if (is_io_callable(callee)) {
            return io_call_type(callee);
        }
        if (callee == "System.out.print" || callee == "System.out.printLn") {
            return Type::void_type();
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(call.callee.get())) {
            const std::string owner = dotted_name(member->object.get());
            const Symbol* owner_symbol = result_.symbols.resolve_global(owner);
            if (owner_symbol != nullptr && owner_symbol->kind == SymbolKind::Struct) {
                if (const Symbol* method = resolve_static_member_call(*member, call)) {
                    return method->type;
                }
                return Type::unknown();
            }
            if ((owner_symbol == nullptr || owner_symbol->kind == SymbolKind::Variable) &&
                !result_.source_modules.contains(first_path_segment(owner))) {
                Type object_type = member->object ? infer_expression(*member->object) : Type::unknown();
                if (const Symbol* method = resolve_member_call(*member, object_type, call)) {
                    return method->type;
                }
                if (object_type.kind != TypeKind::Unknown && object_type.kind != TypeKind::Any) {
                    return Type::unknown();
                }
            }
        }

        const Symbol* symbol = resolve_call_symbol(callee, call);
        if (symbol == nullptr) {
            const std::string member = module_member_suffix(callee);
            if (!member.empty() && result_.source_modules.contains(first_path_segment(callee))) {
                if (const Symbol* imported = resolve_call_symbol(member, call)) {
                    symbol = imported;
                } else {
                    diagnostic(call, "Module `" + first_path_segment(callee) + "` does not export callable `" +
                                     member + "`");
                    return Type::unknown();
                }
            }
        }
        if (symbol == nullptr) {
            if (const BytecodeOpInfo* bytecode = find_bytecode_callable(callee)) {
                return bytecode->arity.has_value() && *bytecode->arity == call.arguments.size()
                           ? Type::void_type()
                           : Type::any();
            }
            diagnostic(call, "Unknown function or callable: " + callee);
            return Type::unknown();
        }
        if (symbol->kind == SymbolKind::Struct) {
            validate_struct_constructor_call(*symbol, call);
            return Type::struct_type(symbol->name);
        }
        if (symbol->kind == SymbolKind::Interface) {
            return Type{TypeKind::Interface, symbol->name};
        }
        if (symbol->kind != SymbolKind::Function) {
            diagnostic(call, "Symbol is not callable: " + callee);
            return Type::unknown();
        }
        validate_call_argument_types(*symbol, call, false, std::nullopt);
        return symbol->type;
    }

    void validate_struct_constructor_call(const Symbol& symbol, const CallExpression& call) {
        if (!call.arguments.empty()) {
            for (const CallArgument& arg : call.arguments) {
                if (!arg.name.empty()) {
                    SemanticDiagnostic diag;
                    diag.message = "Struct constructor `" + symbol.name +
                                   "` does not support keyword argument `" + arg.name + "`";
                    diag.range = arg.range;
                    result_.diagnostics.push_back(std::move(diag));
                }
            }
        }
        if (call.arguments.size() > symbol.fields.size()) {
            diagnostic(call, "Struct constructor `" + symbol.name + "` expects at most " +
                             std::to_string(symbol.fields.size()) + " argument(s), got " +
                             std::to_string(call.arguments.size()));
            return;
        }
        for (std::size_t i = 0; i < call.arguments.size(); i++) {
            if (!call.arguments[i].name.empty()) {
                continue;
            }
            Type value_type = call.arguments[i].value ? infer_expression(*call.arguments[i].value) : Type::primitive(TypeKind::Null);
            if (!is_assignable(symbol.fields[i].type, value_type)) {
                SemanticDiagnostic diag;
                diag.message = "Constructor argument for field `" + symbol.fields[i].name + "` on `" +
                               symbol.name + "` has type " + type_to_string(value_type) + ", expected " +
                               type_to_string(symbol.fields[i].type);
                diag.range = call.arguments[i].range;
                result_.diagnostics.push_back(std::move(diag));
            }
        }
    }

    const Symbol* resolve_static_member_call(const MemberExpression& member, const CallExpression& call) {
        const std::string owner = dotted_name(member.object.get());
        const std::string callee = dotted_name(&member);
        const Symbol* owner_symbol = result_.symbols.resolve_global(owner);
        if (owner_symbol != nullptr && owner_symbol->kind == SymbolKind::Struct) {
            const Symbol* method = resolve_call_symbol(callee, call);
            if (method != nullptr && method->kind == SymbolKind::Function) {
                if (!method->static_method) {
                    diagnostic(call, "Instance method `" + callee + "` must be called on a " +
                                     owner_symbol->name + " value");
                    return nullptr;
                }
                validate_call_argument_types(*method, call, false, std::nullopt);
                return method;
            }
        }
        return nullptr;
    }

    const Symbol* resolve_member_call(const MemberExpression& member,
                                      const Type& object_type,
                                      const CallExpression& call) {
        if (object_type.kind == TypeKind::Struct) {
            const std::string method_name = object_type.name + "." + member.member;
            const Symbol* method = resolve_call_symbol(method_name, call, true);
            if (method != nullptr && method->kind == SymbolKind::Function) {
                if (method->static_method) {
                    diagnostic(call, "Static method `" + method_name + "` must be called as " +
                                     object_type.name + "." + member.member + "(...)");
                    return nullptr;
                }
                validate_call_argument_types(*method, call, true, object_type);
                return method;
            }
            diagnostic(call, "Unknown method `" + member.member + "` on struct " + object_type.name);
            return nullptr;
        }

        if (std::optional<std::string> extension_ns = extension_namespace_for_type(object_type)) {
            const std::string method_name = *extension_ns + "." + member.member;
            const Symbol* method = resolve_call_symbol(method_name, call, true);
            if (method != nullptr && method->kind == SymbolKind::Function) {
                if (is_mutating_extension_method(object_type.kind, member.member)) {
                    validate_mutating_extension_receiver(member, object_type, call);
                }
                validate_call_argument_types(*method, call, true, object_type);
                return method;
            }
            diagnostic(call, "Unknown method `" + member.member + "` on " + type_to_string(object_type));
            return nullptr;
        }

        return nullptr;
    }

    void validate_mutating_extension_receiver(const MemberExpression& member,
                                              const Type& object_type,
                                              const CallExpression& call) {
        auto* receiver = dynamic_cast<const IdentifierExpression*>(member.object.get());
        if (receiver == nullptr) {
            diagnostic(call, "Mutating method `" + member.member + "` on " +
                             type_to_string(object_type) +
                             " must be called on a mutable local binding");
            return;
        }
        const Symbol* symbol = result_.symbols.resolve(receiver->name);
        if (symbol == nullptr) {
            diagnostic(*receiver, "Unknown receiver for mutating method `" + member.member + "`: " + receiver->name);
            return;
        }
        if (symbol->immutable) {
            diagnostic(call, "Cannot call mutating method `" + member.member +
                             "` on immutable binding `" + receiver->name + "`");
        }
    }

    void validate_bytecode_intrinsic_call(const CallExpression& call, bool force_void) {
        if (call.arguments.empty()) {
            diagnostic(call, "bytecode intrinsic requires an opcode string");
            return;
        }
        const LiteralExpression* opcode_literal = string_literal(call.arguments.front().value.get());
        if (opcode_literal == nullptr) {
            SemanticDiagnostic diag;
            diag.message = "bytecode intrinsic first argument must be a string opcode";
            diag.range = call.arguments.front().range;
            result_.diagnostics.push_back(std::move(diag));
            return;
        }

        const std::string opcode = upper_ascii(opcode_literal->token.lexeme);
        if (opcode == "NOP") {
            if (call.arguments.size() > 1) {
                diagnostic(call, "Pseudo opcode NOP does not accept operands");
            }
            return;
        }
        const BytecodeOpInfo* op_info = find_bytecode_operation(opcode);
        if (op_info == nullptr) {
            diagnostic(call, "Unknown bytecode opcode: " + opcode);
            return;
        }

        const std::size_t operand_count = call.arguments.size() - 1;
        if (op_info->arity.has_value()) {
            const std::size_t arity = *op_info->arity;
            const bool valid_count = force_void ? operand_count == arity
                                                : (operand_count == arity || operand_count + 1 == arity);
            if (!valid_count) {
                diagnostic(call, "Opcode " + opcode + " expects " + std::to_string(arity) +
                                 " operand(s); this call provides " + std::to_string(operand_count) +
                                 (force_void ? "" : " explicit operand(s) plus an optional implicit result"));
            }
        }

        for (std::size_t operand_index : mutating_bytecode_operand_indices(opcode, force_void, operand_count)) {
            const std::size_t argument_index = operand_index + 1;
            if (argument_index >= call.arguments.size()) {
                continue;
            }
            auto* ident = dynamic_cast<const IdentifierExpression*>(call.arguments[argument_index].value.get());
            if (ident == nullptr) {
                continue;
            }
            const Symbol* symbol = result_.symbols.resolve(ident->name);
            if (symbol != nullptr && symbol->immutable) {
                SemanticDiagnostic diag;
                diag.message = "Opcode " + opcode + " mutates operand " + std::to_string(operand_index) +
                               "; cannot pass immutable binding `" + ident->name + "`";
                diag.range = call.arguments[argument_index].range;
                result_.diagnostics.push_back(std::move(diag));
            }
        }
    }

    const Symbol* resolve_call_symbol(const std::string& callee,
                                      const CallExpression& call,
                                      bool skip_implicit_receiver = false) {
        auto overload_it = result_.function_overloads.find(callee);
        if (overload_it == result_.function_overloads.end()) {
            return result_.symbols.resolve_global(callee);
        }
        const Symbol* fallback = nullptr;
        const Symbol* best = nullptr;
        int best_score = 1000000;
        for (const Symbol& overload : overload_it->second) {
            if (auto score = call_match_score(overload, call, skip_implicit_receiver);
                score.has_value() && *score < best_score) {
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

    std::optional<int> call_match_score(const Symbol& symbol,
                                        const CallExpression& call,
                                        bool skip_implicit_receiver = false) const {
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
        bool skipped_receiver = false;
        for (const ParameterSymbol& parameter : symbol.parameters) {
            if (skip_implicit_receiver && !skipped_receiver && parameter.name == "self") {
                skipped_receiver = true;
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
            skipped_receiver = false;
            for (const ParameterSymbol& parameter : symbol.parameters) {
                if (skip_implicit_receiver && !skipped_receiver && parameter.name == "self") {
                    skipped_receiver = true;
                    continue;
                }
                if (parameter.name == keyword) {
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

    const Symbol* resolve_bare_escaping_function(const std::string& name) const {
        auto overload_it = result_.function_overloads.find(name);
        if (overload_it != result_.function_overloads.end()) {
            for (const Symbol& overload : overload_it->second) {
                if (overload.escaping && can_call_without_arguments(overload)) {
                    return &overload;
                }
            }
            return nullptr;
        }
        const Symbol* symbol = result_.symbols.resolve_global(name);
        if (symbol != nullptr && symbol->kind == SymbolKind::Function &&
            symbol->escaping && can_call_without_arguments(*symbol)) {
            return symbol;
        }
        return nullptr;
    }

    void validate_call_argument_types(const Symbol& symbol,
                                      const CallExpression& call,
                                      bool skip_implicit_receiver,
                                      std::optional<Type> receiver_type) {
        std::vector<const ParameterSymbol*> positional_parameters;
        std::unordered_map<std::string, const ParameterSymbol*> keyword_parameters;
        bool skipped_receiver = false;
        for (const ParameterSymbol& parameter : symbol.parameters) {
            if (skip_implicit_receiver && !skipped_receiver && parameter.name == "self") {
                skipped_receiver = true;
                if (receiver_type.has_value() && !is_assignable(parameter.type, *receiver_type)) {
                    diagnostic(call, "Receiver for `" + symbol.name + "` has type " +
                                     type_to_string(*receiver_type) + ", expected " +
                                     type_to_string(parameter.type));
                }
                continue;
            }
            if (parameter.keyword_only) {
                keyword_parameters[parameter.name] = &parameter;
            } else {
                positional_parameters.push_back(&parameter);
                keyword_parameters[parameter.name] = &parameter;
            }
        }

        std::size_t positional_index = 0;
        std::unordered_set<std::string> seen_keywords;
        for (const CallArgument& arg : call.arguments) {
            Type arg_type = arg.value ? infer_expression(*arg.value) : Type::primitive(TypeKind::Null);
            const ParameterSymbol* parameter = nullptr;
            if (arg.name.empty()) {
                if (positional_index >= positional_parameters.size()) {
                    diagnostic(call, "Too many positional arguments for `" + symbol.name + "`");
                    positional_index++;
                    continue;
                }
                parameter = positional_parameters[positional_index++];
            } else {
                if (!seen_keywords.insert(arg.name).second) {
                    SemanticDiagnostic diag;
                    diag.message = "Duplicate keyword argument: " + arg.name;
                    diag.range = arg.range;
                    result_.diagnostics.push_back(std::move(diag));
                    continue;
                }
                auto keyword_it = keyword_parameters.find(arg.name);
                if (keyword_it == keyword_parameters.end()) {
                    SemanticDiagnostic diag;
                    diag.message = "Unknown keyword argument `" + arg.name + "` for `" + symbol.name + "`";
                    diag.range = arg.range;
                    result_.diagnostics.push_back(std::move(diag));
                    continue;
                }
                parameter = keyword_it->second;
            }
            if (parameter != nullptr && !is_assignable(parameter->type, arg_type)) {
                SemanticDiagnostic diag;
                diag.message = "Argument `" + parameter->name + "` for `" + symbol.name + "` has type " +
                               type_to_string(arg_type) + ", expected " + type_to_string(parameter->type);
                diag.range = arg.range;
                result_.diagnostics.push_back(std::move(diag));
            }
        }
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
        if (std::optional<std::string> extension_ns = extension_namespace_for_type(object_type)) {
            if (const Symbol* property = result_.symbols.resolve_global(*extension_ns + "." + member.member);
                property != nullptr &&
                property->kind == SymbolKind::Function &&
                property->property_method) {
                validate_call_argument_types(*property, CallExpression{}, true, object_type);
                return property->type;
            }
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
        if (const Symbol* property = result_.symbols.resolve_global(object_type.name + "." + member.member);
            property != nullptr &&
            property->kind == SymbolKind::Function &&
            property->property_method &&
            !property->static_method) {
            return property->type;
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
    std::unordered_map<std::string, const TypeAliasDeclaration*> type_alias_declarations_;
    std::unordered_set<std::string> explicit_exports_;
    std::unordered_map<std::string, SourceRange> export_ranges_;
    std::unordered_set<std::string> exportable_symbols_;
    int in_function_ = 0;
    Type current_return_type_ = Type::void_type();
    int loop_depth_ = 0;

    void dedupe_diagnostics() {
        std::vector<SemanticDiagnostic> unique;
        std::unordered_set<std::string> seen;
        for (SemanticDiagnostic& diagnostic : result_.diagnostics) {
            std::string key = std::to_string(diagnostic.range.start.line) + ":" +
                              std::to_string(diagnostic.range.start.column) + ":" +
                              diagnostic.message;
            if (seen.insert(key).second) {
                unique.push_back(std::move(diagnostic));
            }
        }
        result_.diagnostics = std::move(unique);
    }
};

} // namespace

SemanticResult analyze_semantics(const Program& program) {
    return SemanticAnalyzer().analyze(program);
}

} // namespace axiom
