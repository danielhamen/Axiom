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
        case TypeKind::Any: return std::string("Types");
        case TypeKind::Integer: return std::string("Int");
        case TypeKind::Float: return std::string("Float");
        case TypeKind::Boolean: return std::string("Bool");
        case TypeKind::Character: return std::string("Char");
        case TypeKind::String: return std::string("String");
        case TypeKind::List: return std::string("List");
        case TypeKind::Tuple: return std::string("List");
        case TypeKind::Map: return std::string("Map");
        case TypeKind::Set: return std::string("Set");
        case TypeKind::Vector: return std::string("Vector");
        case TypeKind::Matrix: return std::string("Matrix");
        case TypeKind::Error: return std::string("Error");
        case TypeKind::XML: return std::string("XML");
        case TypeKind::JSON: return std::string("JSON");
        case TypeKind::YAML: return std::string("YAML");
        case TypeKind::CSV: return std::string("CSV");
        default: return std::nullopt;
    }
}

std::string visibility_name(Visibility visibility) {
    switch (visibility) {
        case Visibility::Private: return "private";
        case Visibility::Protected: return "protected";
        case Visibility::Public: return "public";
    }
    return "public";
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
           name == "defer" ||
           name == "entry" ||
           name == "method" ||
           name == "staticmethod" ||
           name == "constructor" ||
           name == "property" ||
           name == "inline" ||
           name == "noinline" ||
           name == "deprecated" ||
           name == "lower" ||
           name == "operator" ||
           name == "omitDir";
}

bool is_operator_function_name(const std::string& name) {
    return name == "==" || name == "!=" ||
           name == "<" || name == "<=" ||
           name == ">" || name == ">=" ||
           name == "+" || name == "-" ||
           name == "*" || name == "/" ||
           name == "%" || name == "in" ||
           name == ":";
}

std::string operator_emitted_name(const std::string& name) {
    if (name == "==") return "op_eq";
    if (name == "!=") return "op_neq";
    if (name == "<") return "op_lt";
    if (name == "<=") return "op_lte";
    if (name == ">") return "op_gt";
    if (name == ">=") return "op_gte";
    if (name == "+") return "op_add";
    if (name == "-") return "op_sub";
    if (name == "*") return "op_mul";
    if (name == "/") return "op_div";
    if (name == "%") return "op_mod";
    if (name == "in" || name == ":") return "op_in";
    return name;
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

std::optional<std::string> io_callable_target(const std::string& name) {
    return (is_io_callable(name) || name == "System.out.print" || name == "System.out.printLn")
               ? std::optional<std::string>(name)
               : std::nullopt;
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
        case TypeKind::Tuple:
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

Type tuple_element_fallback(const Type& tuple) {
    if (tuple.arguments.empty()) {
        return Type::any();
    }
    const Type& first = tuple.arguments.front();
    for (std::size_t i = 1; i < tuple.arguments.size(); i++) {
        if (!is_assignable(first, tuple.arguments[i]) || !is_assignable(tuple.arguments[i], first)) {
            return Type::any();
        }
    }
    return first;
}

void append_unique_type(std::vector<Type>& out, const Type& type) {
    if (type.kind == TypeKind::Union) {
        for (const Type& member : type.arguments) {
            append_unique_type(out, member);
        }
        return;
    }
    const std::string shape = type_to_string(type);
    if (std::ranges::none_of(out, [&](const Type& existing) {
            return type_to_string(existing) == shape;
        })) {
        out.push_back(type);
    }
}

Type merge_literal_types(const std::vector<Type>& types) {
    if (types.empty()) {
        return Type::any();
    }

    Type merged = types.front();
    if (merged.kind == TypeKind::Unknown || merged.kind == TypeKind::Any) {
        return Type::any();
    }

    for (std::size_t i = 1; i < types.size(); i++) {
        const Type& current = types[i];
        if (current.kind == TypeKind::Unknown || current.kind == TypeKind::Any) {
            return Type::any();
        }
        if (is_numeric(merged) && is_numeric(current)) {
            merged = common_numeric_type(merged, current);
            continue;
        }
        if (is_assignable(merged, current) && is_assignable(current, merged)) {
            continue;
        }

        std::vector<Type> union_members;
        append_unique_type(union_members, merged);
        append_unique_type(union_members, current);
        merged = Type::union_type(std::move(union_members));
    }

    return merged;
}

std::optional<std::size_t> integer_literal_index(const Expression* expr) {
    auto* literal = dynamic_cast<const LiteralExpression*>(expr);
    if (literal == nullptr || literal->token.kind != TokenKind::Integer) {
        return std::nullopt;
    }
    try {
        long long value = std::stoll(literal->token.lexeme);
        if (value < 0) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(value);
    } catch (...) {
        return std::nullopt;
    }
}

std::string method_owner_name(const std::string& qualified_method_name) {
    const std::size_t dot = qualified_method_name.rfind('.');
    return dot == std::string::npos ? "" : qualified_method_name.substr(0, dot);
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
        declare_function("dir", Type::list(Type::primitive(TypeKind::String)));
        declare_builtin_collection_methods();
    }

    void declare_function(const std::string& name, Type return_type) {
        Symbol symbol;
        symbol.kind = SymbolKind::Function;
        symbol.name = name;
        symbol.emitted_name = mangle_function_name(name);
        symbol.type = std::move(return_type);
        result_.symbols.declare(std::move(symbol));
    }

    void declare_builtin_collection_methods() {
        declare_builtin_method("List.filter", Type::list(Type::any()),
                               {{"self", Type::list(Type::any()), false, false},
                                {"callback", Type::function(), false, false}});
        declare_builtin_method("List.map", Type::list(Type::any()),
                               {{"self", Type::list(Type::any()), false, false},
                                {"callback", Type::function(), false, false}});
        declare_builtin_method("List.reduce", Type::any(),
                               {{"self", Type::list(Type::any()), false, false},
                                {"callback", Type::function(), false, false}});
        declare_builtin_method("List.reduce", Type::any(),
                               {{"self", Type::list(Type::any()), false, false},
                                {"callback", Type::function(), false, false},
                                {"initial", Type::any(), false, false}});

        declare_builtin_method("Vector.filter", Type::vector(),
                               {{"self", Type::vector(), false, false},
                                {"callback", Type::function(), false, false}});
        declare_builtin_method("Vector.map", Type::vector(),
                               {{"self", Type::vector(), false, false},
                                {"callback", Type::function(), false, false}});
        declare_builtin_method("Vector.reduce", Type::any(),
                               {{"self", Type::vector(), false, false},
                                {"callback", Type::function(), false, false}});
        declare_builtin_method("Vector.reduce", Type::any(),
                               {{"self", Type::vector(), false, false},
                                {"callback", Type::function(), false, false},
                                {"initial", Type::any(), false, false}});
    }

    void declare_builtin_method(const std::string& name,
                                Type return_type,
                                std::vector<ParameterSymbol> parameters) {
        Symbol symbol;
        symbol.kind = SymbolKind::Function;
        symbol.name = name;
        symbol.emitted_name = mangle_function_name(name);
        symbol.type = std::move(return_type);
        symbol.parameters = std::move(parameters);
        result_.function_overloads[name].push_back(symbol);
        result_.symbols.declare(symbol);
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
        if (!ref.union_members.empty()) {
            std::vector<Type> members;
            members.reserve(ref.union_members.size());
            for (const TypeRef& member : ref.union_members) {
                members.push_back(resolve_type_ref(member, validate_unknown, active_aliases));
            }
            Type resolved = Type::union_type(std::move(members));
            resolved.optional = ref.optional;
            return resolved;
        }

        auto alias_it = type_alias_declarations_.find(ref.name);
        if (alias_it != type_alias_declarations_.end()) {
            std::unordered_set<std::string> local_active;
            std::unordered_set<std::string>& active = active_aliases == nullptr ? local_active : *active_aliases;
            Type aliased = resolve_alias(ref.name, active);
            aliased.optional = aliased.optional || ref.optional;
            return aliased;
        }

        Type resolved = type_from_ref(ref);
        if (resolved.kind == TypeKind::Tuple) {
            resolved.arguments.clear();
            for (const TypeRef& element : ref.generic_arguments) {
                resolved.arguments.push_back(resolve_type_ref(element, validate_unknown, active_aliases));
            }
        } else if (resolved.kind == TypeKind::List && !ref.generic_arguments.empty()) {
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
        if (validate_unknown && !ref.bracketed && !ref.generic_arguments.empty() &&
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

    const Symbol* struct_symbol(const std::string& name) const {
        const Symbol* symbol = result_.symbols.resolve_global(name);
        return symbol != nullptr && symbol->kind == SymbolKind::Struct ? symbol : nullptr;
    }

    bool struct_derives_from(const std::string& child, const std::string& ancestor) const {
        if (child.empty() || ancestor.empty()) {
            return false;
        }
        if (child == ancestor) {
            return true;
        }
        std::unordered_set<std::string> seen;
        std::string current = child;
        while (!current.empty() && seen.insert(current).second) {
            const Symbol* symbol = struct_symbol(current);
            if (symbol == nullptr || symbol->parent_struct.empty()) {
                return false;
            }
            if (symbol->parent_struct == ancestor) {
                return true;
            }
            current = symbol->parent_struct;
        }
        return false;
    }

    bool is_struct_access_context(const std::string& owner) const {
        if (current_struct_name_.empty()) {
            return false;
        }
        return struct_derives_from(current_struct_name_, owner);
    }

    bool struct_implements_interface(const std::string& struct_name, const std::string& interface_name) const {
        if (struct_name.empty() || interface_name.empty()) {
            return false;
        }
        std::unordered_set<std::string> seen;
        std::vector<std::string> pending{struct_name};
        while (!pending.empty()) {
            std::string current = pending.back();
            pending.pop_back();
            if (!seen.insert(current).second) {
                continue;
            }
            const Symbol* st = struct_symbol(current);
            if (st == nullptr) {
                continue;
            }
            for (const std::string& iface : st->interfaces) {
                if (iface == interface_name) {
                    return true;
                }
            }
            if (!st->parent_struct.empty()) {
                pending.push_back(st->parent_struct);
            }
        }
        return false;
    }

    bool can_access_visibility(const std::string& owner, Visibility visibility) const {
        switch (visibility) {
            case Visibility::Public:
                return true;
            case Visibility::Private:
                return !current_struct_name_.empty() && current_struct_name_ == owner;
            case Visibility::Protected:
                return is_struct_access_context(owner);
        }
        return false;
    }

    bool semantic_is_assignable(const Type& target, const Type& value) const {
        if (target.kind == TypeKind::Union) {
            if (value.kind == TypeKind::Union) {
                return std::ranges::all_of(value.arguments, [&](const Type& value_member) {
                    return semantic_is_assignable(target, value_member);
                });
            }
            return std::ranges::any_of(target.arguments, [&](const Type& member) {
                return semantic_is_assignable(member, value);
            });
        }
        if (value.kind == TypeKind::Union) {
            return std::ranges::all_of(value.arguments, [&](const Type& member) {
                return semantic_is_assignable(target, member);
            });
        }
        if (is_assignable(target, value)) {
            return true;
        }
        if (target.kind == TypeKind::Interface && value.kind == TypeKind::Struct) {
            return struct_implements_interface(value.name, target.name);
        }
        if (target.kind == TypeKind::Struct && value.kind == TypeKind::Struct) {
            return struct_derives_from(value.name, target.name);
        }
        return false;
    }

    const StructFieldSymbol* find_struct_field(const std::string& type_name,
                                               const std::string& field_name,
                                               std::string* owner_name = nullptr) const {
        std::unordered_set<std::string> seen;
        std::string current = type_name;
        while (!current.empty() && seen.insert(current).second) {
            const Symbol* st = struct_symbol(current);
            if (st == nullptr) {
                return nullptr;
            }
            for (const StructFieldSymbol& field : st->fields) {
                if (field.name == field_name) {
                    if (owner_name != nullptr) {
                        *owner_name = current;
                    }
                    return &field;
                }
            }
            current = st->parent_struct;
        }
        return nullptr;
    }

    const Symbol* find_struct_method(const std::string& type_name,
                                     const std::string& method_name,
                                     bool static_method,
                                     std::string* owner_name = nullptr) const {
        std::unordered_set<std::string> seen;
        std::string current = type_name;
        while (!current.empty() && seen.insert(current).second) {
            const std::string qualified = current + "." + method_name;
            const Symbol* method = result_.symbols.resolve_global(qualified);
            if (method != nullptr && method->kind == SymbolKind::Function && method->static_method == static_method) {
                if (owner_name != nullptr) {
                    *owner_name = current;
                }
                return method;
            }
            const Symbol* st = struct_symbol(current);
            if (st == nullptr) {
                return nullptr;
            }
            current = st->parent_struct;
        }
        return nullptr;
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
            if (decorator.name == "constructor") {
                if (!is_struct_method) {
                    diagnostic_decorator(decorator, "@constructor is only valid on struct methods");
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
            if (decorator.name == "defer") {
                if (target != "function" || is_struct_method || is_namespace_member) {
                    diagnostic_decorator(decorator, "@defer is only valid on top-level non-method functions");
                }
                continue;
            }
            if (decorator.name == "entry") {
                if (target != "function" || is_struct_method || is_namespace_member) {
                    diagnostic_decorator(decorator, "@entry is only valid on top-level non-method functions");
                }
                continue;
            }
            if (decorator.name == "inline" || decorator.name == "noinline") {
                if (target != "function") {
                    diagnostic_decorator(decorator, "@" + decorator.name + " is only valid on functions");
                }
                continue;
            }
            if (decorator.name == "lower") {
                if (target != "function" || is_struct_method) {
                    diagnostic_decorator(decorator, "@lower is only valid on functions and namespace extension methods");
                }
                continue;
            }
            if (decorator.name == "operator") {
                if (target != "function" || !is_struct_method) {
                    diagnostic_decorator(decorator, "@operator is only valid on struct methods");
                }
                continue;
            }
            if (decorator.name == "deprecated") {
                continue;
            }
            if (decorator.name == "omitDir") {
                if (target != "function" && target != "variable") {
                    diagnostic_decorator(decorator, "@omitDir is only valid on functions, methods, and callable variables");
                }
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
        const bool has_constructor = has_decorator(fn.decorators, "constructor");
        const bool has_defer = has_decorator(fn.decorators, "defer");
        const bool has_entry = has_decorator(fn.decorators, "entry");
        const bool has_operator = has_decorator(fn.decorators, "operator");
        if (is_operator_function_name(fn.name) && !has_operator) {
            diagnostic(fn, "Operator function `" + fn.name + "` must be annotated with @operator");
        }
        if (is_struct_method) {
            const bool has_method = has_decorator(fn.decorators, "method");
            const bool has_staticmethod = has_decorator(fn.decorators, "staticmethod");
            if (has_operator) {
                if (is_static_struct_method) {
                    diagnostic(fn, "@operator is not valid on static struct methods");
                }
                if (!is_operator_function_name(fn.name)) {
                    diagnostic(fn, "@operator method `" + fn.name + "` must use an overloadable operator name");
                }
                if (has_method || has_staticmethod || has_property || has_constructor) {
                    diagnostic(fn, "@operator method `" + fn.name + "` cannot also use @method, @staticmethod, @property, or @constructor");
                }
                if (fn.parameters.size() != 2) {
                    diagnostic(fn, "@operator method `" + fn.name + "` must take exactly two operands");
                }
            } else if (has_constructor) {
                if (is_static_struct_method) {
                    diagnostic(fn, "@constructor is not valid on static struct method `" + fn.name + "`");
                }
                if (fn.name != "init") {
                    diagnostic(fn, "@constructor must annotate a method named `init`");
                }
                if (has_method || has_staticmethod || has_property) {
                    diagnostic(fn, "@constructor method `" + fn.name + "` cannot also use @method, @staticmethod, or @property");
                }
                if (fn.return_type.has_value()) {
                    diagnostic(fn, "@constructor method `" + fn.name + "` cannot declare a return type");
                }
            } else if (is_static_struct_method) {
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
        } else if (has_constructor) {
            diagnostic(fn, "@constructor is only valid on struct methods");
        }
        if (has_defer) {
            if (is_struct_method || is_namespace_member) {
                diagnostic(fn, "@defer is only valid on top-level non-method functions");
            }
            if (!fn.parameters.empty()) {
                diagnostic(fn, "@defer function `" + fn.name + "` cannot take parameters");
            }
            if (fn.return_type.has_value()) {
                const Type return_type = resolve_type_ref(*fn.return_type, false);
                if (return_type.kind != TypeKind::Void) {
                    diagnostic(fn, "@defer function `" + fn.name + "` must not declare a non-Void return type");
                }
            }
            if (has_decorator(fn.decorators, "escaping")) {
                diagnostic(fn, "@defer function `" + fn.name + "` cannot also use @escaping");
            }
        }
        if (has_entry) {
            if (is_struct_method || is_namespace_member) {
                diagnostic(fn, "@entry is only valid on top-level non-method functions");
            }
            if (!fn.parameters.empty()) {
                diagnostic(fn, "@entry function `" + fn.name + "` cannot take parameters");
            }
            if (fn.return_type.has_value()) {
                const Type return_type = resolve_type_ref(*fn.return_type, false);
                if (return_type.kind != TypeKind::Void) {
                    diagnostic(fn, "@entry function `" + fn.name + "` must not declare a non-Void return type");
                }
            }
            if (has_defer) {
                diagnostic(fn, "@entry function `" + fn.name + "` cannot also use @defer");
            }
            if (has_decorator(fn.decorators, "escaping")) {
                diagnostic(fn, "@entry function `" + fn.name + "` cannot also use @escaping");
            }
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
                if (!semantic_is_assignable(parameter_type, default_type)) {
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
    }

    bool same_declared_type(const std::optional<TypeRef>& lhs, const std::optional<TypeRef>& rhs) {
        const Type left = lhs ? resolve_type_ref(*lhs, false) : Type::any();
        const Type right = rhs ? resolve_type_ref(*rhs, false) : Type::any();
        return type_to_string(left) == type_to_string(right);
    }

    void validate_override_signature(const StructDeclaration& st,
                                     const FunctionDeclaration& method,
                                     bool method_is_static,
                                     const Symbol& parent_method) {
        if (parent_method.static_method != method_is_static) {
            diagnostic(method, "Method `" + method.name + "` on struct " + st.name +
                               " cannot change static/instance kind from inherited declaration");
            return;
        }
        if (parent_method.property_method != has_decorator(method.decorators, "property")) {
            diagnostic(method, "Method `" + method.name + "` on struct " + st.name +
                               " cannot change property/method kind from inherited declaration");
        }
        std::size_t parent_offset = parent_method.static_method ? 0 : 1;
        if (parent_method.parameters.size() < parent_offset ||
            method.parameters.size() != parent_method.parameters.size() - parent_offset) {
            diagnostic(method, "Override for `" + method.name + "` on struct " + st.name +
                               " must keep the same parameter count as the inherited method");
            return;
        }
        for (std::size_t i = 0; i < method.parameters.size(); i++) {
            const Parameter& parameter = method.parameters[i];
            const ParameterSymbol& parent_parameter = parent_method.parameters[i + parent_offset];
            if (parameter.keyword_only != parent_parameter.keyword_only) {
                diagnostic(method, "Override for `" + method.name + "` on struct " + st.name +
                                   " must preserve keyword-only parameter positions");
            }
            const Type parameter_type = parameter.type ? resolve_type_ref(*parameter.type, false) : Type::any();
            if (type_to_string(parameter_type) != type_to_string(parent_parameter.type)) {
                SemanticDiagnostic diag;
                diag.message = "Override parameter `" + parameter.name + "` on `" + method.name +
                               "` has type " + type_to_string(parameter_type) + ", expected " +
                               type_to_string(parent_parameter.type);
                diag.range = parameter.range;
                result_.diagnostics.push_back(std::move(diag));
            }
        }
        const Type method_return = method.return_type ? resolve_type_ref(*method.return_type, false) : Type::any();
        if (!semantic_is_assignable(parent_method.type, method_return)) {
            diagnostic(method, "Override for `" + method.name + "` on struct " + st.name +
                               " has return type " + type_to_string(method_return) + ", expected " +
                               type_to_string(parent_method.type));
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
                if (!semantic_is_assignable(field_type, default_type)) {
                    diagnostic(*field, "Default value for field `" + field->name + "` has type " +
                                       type_to_string(default_type) + ", expected " + type_to_string(field_type));
                }
            }
        }

        if (const Symbol* parent = st.parent ? struct_symbol(st.parent->name) : nullptr; parent != nullptr) {
            for (const auto& field : st.fields) {
                if (find_struct_field(parent->name, field->name) != nullptr) {
                    diagnostic(*field, "Field `" + field->name + "` on struct " + st.name +
                                       " cannot shadow inherited field of the same name");
                }
            }
            for (const auto& method : st.methods) {
                if (!method->function) {
                    continue;
                }
                std::string inherited_owner;
                if (const Symbol* inherited = find_struct_method(parent->name,
                                                                 method->function->name,
                                                                 method->is_static,
                                                                 &inherited_owner);
                    inherited != nullptr) {
                    validate_override_signature(st, *method->function, method->is_static, *inherited);
                } else {
                    const Symbol* opposite = find_struct_method(parent->name,
                                                                method->function->name,
                                                                !method->is_static,
                                                                &inherited_owner);
                    if (opposite != nullptr) {
                        diagnostic(*method->function, "Method `" + method->function->name + "` on struct " +
                                                      st.name +
                                                      " cannot change static/instance kind from inherited declaration");
                    }
                }
            }
        }

        for (const TypeRef& interface_ref : st.interfaces) {
            const InterfaceDeclaration* iface = nullptr;
            if (auto it = interface_declarations_.find(interface_ref.name); it != interface_declarations_.end()) {
                iface = it->second;
            }
            if (iface == nullptr) {
                continue;
            }
            for (const auto& required : iface->methods) {
                std::string owner_name;
                const Symbol* implemented = find_struct_method(st.name, required->name, false, &owner_name);
                if (implemented == nullptr) {
                    diagnostic(st, "Struct " + st.name + " implements " + interface_ref.name +
                                   " but is missing method `" + required->name + "`");
                    continue;
                }
                if (implemented->property_method) {
                    diagnostic(*required, "Interface method `" + required->name +
                                          "` cannot be implemented by a property on struct " + st.name);
                }
                if (implemented->parameters.size() < 1 ||
                    implemented->parameters.size() - 1 != required->parameters.size()) {
                    diagnostic(st, "Method `" + required->name + "` on struct " + st.name +
                                   " does not match interface `" + interface_ref.name +
                                   "` parameter count");
                    continue;
                }
                for (std::size_t i = 0; i < required->parameters.size(); i++) {
                    const Type required_type = required->parameters[i].type
                                                   ? resolve_type_ref(*required->parameters[i].type, false)
                                                   : Type::any();
                    const ParameterSymbol& implemented_param = implemented->parameters[i + 1];
                    if (required->parameters[i].keyword_only != implemented_param.keyword_only) {
                        diagnostic(st, "Method `" + required->name + "` on struct " + st.name +
                                       " must preserve keyword-only parameters from interface `" +
                                       interface_ref.name + "`");
                    }
                    if (type_to_string(required_type) != type_to_string(implemented_param.type)) {
                        diagnostic(st, "Method `" + required->name + "` on struct " + st.name +
                                       " has parameter type " + type_to_string(implemented_param.type) +
                                       ", expected " + type_to_string(required_type) + " from interface `" +
                                       interface_ref.name + "`");
                    }
                }
                const Type required_return = required->return_type ? resolve_type_ref(*required->return_type, false) : Type::any();
                if (!semantic_is_assignable(required_return, implemented->type)) {
                    diagnostic(st, "Method `" + required->name + "` on struct " + st.name +
                                   " has return type " + type_to_string(implemented->type) + ", expected " +
                                   type_to_string(required_return) + " from interface `" + interface_ref.name + "`");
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
                interface_declarations_[iface->name] = iface;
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
                        false,
                        Visibility::Public,
                        false,
                    });
                }
                if (!result_.symbols.declare(std::move(symbol))) {
                    diagnostic(*iface, "Duplicate global symbol: " + iface->name);
                }
            } else if (auto* st = dynamic_cast<StructDeclaration*>(declaration.get())) {
                struct_declarations_[st->name] = st;
                Symbol symbol;
                symbol.kind = SymbolKind::Struct;
                symbol.name = st->name;
                symbol.type = Type::struct_type(st->name);
                symbol.exported = explicit_exports_.contains(st->name);
                symbol.parent_struct = st->parent ? st->parent->name : "";
                for (const TypeRef& interface_ref : st->interfaces) {
                    symbol.interfaces.push_back(interface_ref.name);
                }
                bool found_constructor = false;
                std::unordered_set<std::string> fields;
                for (const auto& field : st->fields) {
                    if (!fields.insert(field->name).second) {
                        diagnostic(*field, "Duplicate field in struct " + st->name + ": " + field->name);
                    }
                    symbol.fields.push_back(StructFieldSymbol{
                        field->name,
                        field->type ? resolve_type_ref(*field->type, false) : Type::any(),
                        field->immutable,
                        field->default_value != nullptr,
                        field->visibility,
                        false,
                    });
                }
                for (const auto& method : st->methods) {
                    if (!method->function || !has_decorator(method->function->decorators, "constructor")) {
                        continue;
                    }
                    if (found_constructor) {
                        diagnostic(*method->function, "Struct `" + st->name + "` can only define one @constructor method");
                        continue;
                    }
                    found_constructor = true;
                    symbol.constructor_method = true;
                    symbol.constructor_emitted_name = st->name + "_" + method->function->name;
                    for (const Parameter& parameter : method->function->parameters) {
                        symbol.parameters.push_back(ParameterSymbol{
                            parameter.name,
                            parameter.type ? resolve_type_ref(*parameter.type, false) : Type::any(),
                            parameter.default_value != nullptr,
                            parameter.keyword_only,
                        });
                    }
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
        const bool deferred = has_decorator(fn.decorators, "defer");
        const bool entry = has_decorator(fn.decorators, "entry");
        if (entry) {
            if (!entry_function_name_.empty()) {
                diagnostic(fn, "Multiple @entry functions are not allowed; first entry is `" + entry_function_name_ + "`");
            } else {
                entry_function_name_ = source_name;
            }
        }
        auto overload_it = result_.function_overloads.find(source_name);
        if ((deferred || entry) && overload_it != result_.function_overloads.end() && !overload_it->second.empty()) {
            diagnostic(fn, "@" + std::string(deferred ? "defer" : "entry") + " function `" + source_name + "` cannot be overloaded");
        } else if (!deferred && !entry && overload_it != result_.function_overloads.end()) {
            for (const Symbol& overload : overload_it->second) {
                if (overload.deferred) {
                    diagnostic(fn, "Function `" + source_name + "` cannot overload an @defer function");
                    break;
                }
                if (overload.entry) {
                    diagnostic(fn, "Function `" + source_name + "` cannot overload an @entry function");
                    break;
                }
            }
        }
        Symbol symbol;
        symbol.kind = SymbolKind::Function;
        symbol.name = source_name;
        symbol.emitted_name = unique_emitted_name(source_name, emitted_name);
        symbol.type = fn.return_type ? resolve_type_ref(*fn.return_type, false) : Type::any();
        symbol.property_method = has_decorator(fn.decorators, "property");
        symbol.escaping = has_decorator(fn.decorators, "escaping");
        symbol.deferred = deferred;
        symbol.entry = entry;
        symbol.lowered = has_decorator(fn.decorators, "lower");
        symbol.omit_dir = has_decorator(fn.decorators, "omitDir");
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
        const bool is_operator = has_decorator(method.function->decorators, "operator");
        method_symbol.kind = SymbolKind::Function;
        method_symbol.name = st.name + "." + method.function->name;
        method_symbol.emitted_name = st.name + "_" + operator_emitted_name(method.function->name);
        method_symbol.type = method.function->return_type ? resolve_type_ref(*method.function->return_type, false) : Type::any();
        method_symbol.static_method = method.is_static;
        method_symbol.property_method = has_decorator(method.function->decorators, "property");
        method_symbol.constructor_method = has_decorator(method.function->decorators, "constructor");
        method_symbol.operator_method = is_operator;
        method_symbol.escaping = false;
        method_symbol.lowered = has_decorator(method.function->decorators, "lower");
        method_symbol.omit_dir = has_decorator(method.function->decorators, "omitDir");
        method_symbol.exported = false;
        method_symbol.visibility = method.visibility;
        if (!method.is_static && !is_operator) {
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
        } else if (auto* destructuring = dynamic_cast<const DestructuringDeclaration*>(&statement)) {
            analyze_destructuring(*destructuring);
        } else if (auto* fn = dynamic_cast<const FunctionDeclaration*>(&statement)) {
            analyze_function(*fn, fn->name);
        } else if (auto* iface = dynamic_cast<const InterfaceDeclaration*>(&statement)) {
            analyze_interface(*iface);
        } else if (auto* st = dynamic_cast<const StructDeclaration*>(&statement)) {
            for (const auto& method : st->methods) {
                if (method->function) {
                    analyze_function(*method->function,
                                     st->name + "." + method->function->name,
                                     st->name,
                                     !method->is_static);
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
        if (declared.kind != TypeKind::Unknown && !semantic_is_assignable(declared, init)) {
            diagnostic(var, "Cannot assign " + type_to_string(init) + " to " + type_to_string(declared));
        }
        Symbol symbol;
        symbol.kind = SymbolKind::Variable;
        symbol.name = var.name;
        symbol.type = declared.kind == TypeKind::Unknown ? init : declared;
        symbol.immutable = var.immutable;
        if (var.initializer) {
            symbol.callable_target = resolve_function_reference(*var.initializer);
        }
        symbol.omit_dir = has_decorator(var.decorators, "omitDir");
        if (!result_.symbols.declare(std::move(symbol))) {
            diagnostic(var, "Duplicate local symbol: " + var.name);
        }
    }

    Type pattern_entry_type(const Type& source_type, const BindingPatternEntry& entry, std::size_t index) {
        if (entry.rest) {
            if (source_type.kind == TypeKind::Map) {
                return source_type;
            }
            if ((source_type.kind == TypeKind::List || source_type.kind == TypeKind::Set) && !source_type.arguments.empty()) {
                return Type::list(source_type.arguments.front());
            }
            return Type::list(Type::any());
        }
        if (source_type.kind == TypeKind::Tuple) {
            return index < source_type.arguments.size() ? source_type.arguments[index] : Type::any();
        }
        if ((source_type.kind == TypeKind::List || source_type.kind == TypeKind::Set) && !source_type.arguments.empty()) {
            return source_type.arguments.front();
        }
        if (source_type.kind == TypeKind::Map && source_type.arguments.size() >= 2) {
            return source_type.arguments[1];
        }
        if (source_type.kind == TypeKind::Struct && !entry.key.empty()) {
            if (const StructFieldSymbol* field = find_struct_field(source_type.name, entry.key)) {
                return field->type;
            }
        }
        if (entry.default_value) {
            Type default_type = infer_expression(*entry.default_value);
            if (source_type.kind == TypeKind::Null || source_type.kind == TypeKind::Unknown ||
                source_type.kind == TypeKind::Any) {
                return default_type;
            }
        }
        return Type::any();
    }

    void declare_pattern(const BindingPattern& pattern,
                         const Type& source_type,
                         bool immutable,
                         const AstNode& owner) {
        if (pattern.kind == BindingPatternKind::Identifier) {
            Symbol symbol;
            symbol.kind = SymbolKind::Variable;
            symbol.name = pattern.name;
            symbol.type = source_type.kind == TypeKind::Unknown ? Type::any() : source_type;
            symbol.immutable = immutable;
            if (!result_.symbols.declare(std::move(symbol))) {
                diagnostic(owner, "Duplicate local symbol in destructuring pattern: " + pattern.name);
            }
            return;
        }
        for (std::size_t i = 0; i < pattern.entries.size(); i++) {
            const BindingPatternEntry& entry = pattern.entries[i];
            Type entry_type = pattern_entry_type(source_type, entry, i);
            if (entry.default_value) {
                Type default_type = infer_expression(*entry.default_value);
                if (entry_type.kind == TypeKind::Null || entry_type.kind == TypeKind::Unknown ||
                    entry_type.kind == TypeKind::Any) {
                    entry_type = default_type;
                }
                if (!semantic_is_assignable(entry_type, default_type) && !semantic_is_assignable(default_type, entry_type)) {
                    diagnostic(*entry.default_value, "Destructuring default has type " +
                                                     type_to_string(default_type) + ", expected " +
                                                     type_to_string(entry_type));
                }
            }
            if (entry.pattern) {
                declare_pattern(*entry.pattern, entry_type, immutable, owner);
            }
        }
    }

    void analyze_destructuring(const DestructuringDeclaration& decl) {
        Type init = decl.initializer ? infer_expression(*decl.initializer) : Type::primitive(TypeKind::Null);
        declare_pattern(decl.pattern, init, decl.immutable, decl);
    }

    void analyze_function(const FunctionDeclaration& fn,
                          const std::string& symbol_name,
                          const std::string& owner_struct = "",
                          bool bind_self = false) {
        const Symbol* fn_symbol = result_.symbols.resolve_global(symbol_name);
        const std::string previous_struct = current_struct_name_;
        const bool previous_static = current_method_static_;
        current_return_type_ = fn_symbol == nullptr ? Type::any() : fn_symbol->type;
        current_struct_name_ = owner_struct;
        current_method_static_ = !owner_struct.empty() && fn_symbol != nullptr && fn_symbol->static_method;
        in_function_++;
        result_.symbols.push_scope();
        if (bind_self && !owner_struct.empty()) {
            Symbol self;
            self.kind = SymbolKind::Variable;
            self.name = "self";
            self.type = Type::struct_type(owner_struct);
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
        current_struct_name_ = previous_struct;
        current_method_static_ = previous_static;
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
            !semantic_is_assignable(current_return_type_, value)) {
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
                return Type::function();
            }
            if (symbol->kind != SymbolKind::Variable && symbol->kind != SymbolKind::Namespace) {
                diagnostic(*ident, "Symbol `" + ident->name + "` is not a value");
                return Type::unknown();
            }
            return symbol->type;
        }
        if (auto* fn = dynamic_cast<const FunctionExpression*>(&expr)) {
            analyze_function_expression(*fn);
            return Type::function();
        }
        if (auto* lit = dynamic_cast<const LiteralExpression*>(&expr)) {
            switch (lit->token.kind) {
                case TokenKind::Integer: return Type::primitive(TypeKind::Integer);
                case TokenKind::Float: return Type::primitive(TypeKind::Float);
                case TokenKind::Char: return Type::primitive(TypeKind::Character);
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
        if (auto* doc = dynamic_cast<const DocumentExpression*>(&expr)) {
            if (doc->value) {
                infer_expression(*doc->value);
            }
            for (const DocumentTemplateSegment& segment : doc->segments) {
                if (segment.expression) {
                    infer_expression(*segment.expression);
                }
            }
            if (doc->format == "XML") return Type::primitive(TypeKind::XML);
            if (doc->format == "JSON") return Type::primitive(TypeKind::JSON);
            if (doc->format == "YAML") return Type::primitive(TypeKind::YAML);
            if (doc->format == "CSV") return Type::primitive(TypeKind::CSV);
            if (doc->format == "String") return Type::primitive(TypeKind::String);
            return Type::unknown();
        }
        if (auto* unary = dynamic_cast<const UnaryExpression*>(&expr)) {
            Type operand = unary->operand ? infer_expression(*unary->operand) : Type::unknown();
            if (unary->op.kind == TokenKind::Tilde) {
                if (operand.kind != TypeKind::Integer &&
                    operand.kind != TypeKind::Any &&
                    operand.kind != TypeKind::Unknown) {
                    diagnostic(*unary, "Bitwise complement requires Int, received " + type_to_string(operand));
                }
                return Type::primitive(TypeKind::Integer);
            }
            return (unary->op.kind == TokenKind::Bang || unary->op.kind == TokenKind::KeywordNot)
                       ? Type::primitive(TypeKind::Boolean)
                       : operand;
        }
        if (auto* conditional = dynamic_cast<const ConditionalExpression*>(&expr)) {
            if (conditional->condition) {
                infer_expression(*conditional->condition);
            }
            Type then_type = conditional->then_branch ? infer_expression(*conditional->then_branch) : Type::primitive(TypeKind::Null);
            Type else_type = conditional->else_branch ? infer_expression(*conditional->else_branch) : Type::primitive(TypeKind::Null);
            if (semantic_is_assignable(then_type, else_type)) {
                return then_type;
            }
            if (semantic_is_assignable(else_type, then_type)) {
                return else_type;
            }
            return Type::union_type({then_type, else_type});
        }
        if (auto* type_check = dynamic_cast<const TypeCheckExpression*>(&expr)) {
            if (type_check->value) {
                infer_expression(*type_check->value);
            }
            resolve_type_ref(type_check->target_type);
            return Type::primitive(TypeKind::Boolean);
        }
        if (auto* cast = dynamic_cast<const CastExpression*>(&expr)) {
            if (cast->value) {
                infer_expression(*cast->value);
            }
            return resolve_type_ref(cast->target_type);
        }
        if (auto* spread = dynamic_cast<const SpreadExpression*>(&expr)) {
            return spread->value ? infer_expression(*spread->value) : Type::unknown();
        }
        if (auto* binary = dynamic_cast<const BinaryExpression*>(&expr)) {
            Type lhs = binary->left ? infer_expression(*binary->left) : Type::unknown();
            if (binary->op.kind == TokenKind::PipeForward) {
                if (auto* call = dynamic_cast<const CallExpression*>(binary->right.get())) {
                    if (call->callee) {
                        infer_expression(*call->callee);
                    }
                    for (const CallArgument& argument : call->arguments) {
                        if (argument.value) {
                            infer_expression(*argument.value);
                        }
                    }
                } else if (binary->right) {
                    infer_expression(*binary->right);
                }
                return Type::any();
            }
            Type rhs = binary->right ? infer_expression(*binary->right) : Type::unknown();
            if (binary->op.kind == TokenKind::Amp ||
                binary->op.kind == TokenKind::Pipe ||
                binary->op.kind == TokenKind::Caret ||
                binary->op.kind == TokenKind::ShiftLeft ||
                binary->op.kind == TokenKind::ShiftRight) {
                const auto valid_integer = [](const Type& type) {
                    return type.kind == TypeKind::Integer ||
                           type.kind == TypeKind::Any ||
                           type.kind == TypeKind::Unknown;
                };
                if (!valid_integer(lhs) || !valid_integer(rhs)) {
                    diagnostic(*binary,
                               "Bitwise operator `" + binary->op.lexeme +
                                   "` requires Int operands, received " +
                                   type_to_string(lhs) + " and " + type_to_string(rhs));
                }
                return Type::primitive(TypeKind::Integer);
            }
            switch (binary->op.kind) {
                case TokenKind::EqualEqual:
                case TokenKind::BangEqual:
                case TokenKind::LeftAngle:
                case TokenKind::RightAngle:
                case TokenKind::LessEqual:
                case TokenKind::GreaterEqual:
                case TokenKind::KeywordIn:
                case TokenKind::Colon:
                case TokenKind::Probabilistic:
                case TokenKind::AndAnd:
                case TokenKind::KeywordAnd:
                case TokenKind::OrOr:
                case TokenKind::KeywordOr:
                    return Type::primitive(TypeKind::Boolean);
                case TokenKind::NullCoalesce:
                    return semantic_is_assignable(lhs, rhs) ? lhs : Type::union_type({lhs, rhs});
                case TokenKind::Plus:
                    if (lhs.kind == TypeKind::String || rhs.kind == TypeKind::String) {
                        return Type::primitive(TypeKind::String);
                    }
                    return common_numeric_type(lhs, rhs);
                case TokenKind::Slash:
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
                    if (symbol->type.kind == TypeKind::Function || !symbol->callable_target.empty()) {
                        diagnostic(*target, "Function reference bindings cannot be reassigned");
                        return symbol->type;
                    }
                    if (symbol->immutable) {
                        diagnostic(*target, "Cannot assign to immutable binding: " + target->name);
                    }
                    if (assignment->op.kind == TokenKind::AmpEqual ||
                        assignment->op.kind == TokenKind::PipeEqual ||
                        assignment->op.kind == TokenKind::CaretEqual ||
                        assignment->op.kind == TokenKind::ShiftLeftEqual ||
                        assignment->op.kind == TokenKind::ShiftRightEqual) {
                        if (symbol->type.kind != TypeKind::Integer || value.kind != TypeKind::Integer) {
                            diagnostic(*assignment,
                                       "Bitwise assignment `" + assignment->op.lexeme +
                                           "` requires Int operands, received " +
                                           type_to_string(symbol->type) + " and " +
                                           type_to_string(value));
                        }
                    }
                    if (!semantic_is_assignable(symbol->type, value)) {
                        diagnostic(*assignment, "Cannot assign " + type_to_string(value) + " to " +
                                                type_to_string(symbol->type));
                    }
                    return symbol->type;
                }
            } else if (auto* member = dynamic_cast<MemberExpression*>(assignment->target.get())) {
                Type object_type = member->object ? infer_expression(*member->object) : Type::unknown();
                if (object_type.kind == TypeKind::Struct) {
                    std::string field_owner;
                    const StructFieldSymbol* field = find_struct_field(object_type.name, member->member, &field_owner);
                    if (field == nullptr) {
                        diagnostic(*member, "Unknown field " + member->member + " on struct " + object_type.name);
                    } else {
                        if (!can_access_visibility(field_owner, field->visibility)) {
                            diagnostic(*member, "Cannot assign " + visibility_name(field->visibility) +
                                               " field `" + member->member + "` on struct " + field_owner);
                            return Type::unknown();
                        }
                        if (field->immutable) {
                            diagnostic(*member, "Cannot assign to immutable field `" + member->member +
                                                "` on struct " + object_type.name);
                        }
                        if (!semantic_is_assignable(field->type, value)) {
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
                if (auto* list = dynamic_cast<ListExpression*>(assignment->target.get())) {
                    for (const auto& target_item : list->elements) {
                        if (target_item) {
                            infer_expression(*target_item);
                        }
                    }
                    return value;
                }
                if (auto* map = dynamic_cast<MapExpression*>(assignment->target.get())) {
                    for (const MapEntry& entry : map->entries) {
                        if (entry.value) {
                            infer_expression(*entry.value);
                        }
                    }
                    return value;
                }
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
            if (object.kind == TypeKind::Tuple) {
                if (std::optional<std::size_t> idx = integer_literal_index(index->index.get());
                    idx.has_value() && *idx < object.arguments.size()) {
                    return object.arguments[*idx];
                }
                return tuple_element_fallback(object);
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
            if (list->elements.empty()) {
                return Type::list();
            }
            std::vector<Type> elements;
            elements.reserve(list->elements.size());
            for (const auto& item : list->elements) {
                if (auto* spread = dynamic_cast<const SpreadExpression*>(item.get())) {
                    Type spread_type = spread->value ? infer_expression(*spread->value) : Type::unknown();
                    if (spread_type.kind == TypeKind::Tuple) {
                        elements.insert(elements.end(), spread_type.arguments.begin(), spread_type.arguments.end());
                    } else if ((spread_type.kind == TypeKind::List || spread_type.kind == TypeKind::Set) &&
                               !spread_type.arguments.empty()) {
                        elements.push_back(spread_type.arguments.front());
                    } else {
                        elements.push_back(Type::any());
                    }
                    continue;
                }
                elements.push_back(infer_expression(*item));
            }
            return Type::tuple(std::move(elements));
        }
        if (auto* map = dynamic_cast<const MapExpression*>(&expr)) {
            Type key = Type::primitive(TypeKind::String);
            Type value = Type::any();
            if (map->generator_iterable) {
                Type iterable = infer_expression(*map->generator_iterable);
                result_.symbols.push_scope();
                declare_generator_binding(map->generator_binding, iterable_element_type(iterable));
                if (!map->entries.empty()) {
                    const MapEntry& entry = map->entries.front();
                    if (entry.key) {
                        key = infer_expression(*entry.key);
                    }
                    if (entry.value) {
                        value = infer_expression(*entry.value);
                    }
                }
                if (map->generator_filter) {
                    infer_expression(*map->generator_filter);
                }
                result_.symbols.pop_scope();
                return Type::map(key, value);
            }
            std::vector<Type> key_types;
            std::vector<Type> value_types;
            for (const MapEntry& entry : map->entries) {
                if (auto* spread = dynamic_cast<const SpreadExpression*>(entry.key.get());
                    spread != nullptr && entry.value == nullptr) {
                    Type spread_type = spread->value ? infer_expression(*spread->value) : Type::unknown();
                    if (spread_type.kind == TypeKind::Map && spread_type.arguments.size() >= 2) {
                        key_types.push_back(spread_type.arguments[0]);
                        value_types.push_back(spread_type.arguments[1]);
                    } else {
                        key_types.push_back(Type::primitive(TypeKind::String));
                        value_types.push_back(Type::any());
                    }
                    continue;
                }
                if (entry.key) {
                    key_types.push_back(infer_expression(*entry.key));
                }
                if (entry.value) {
                    value_types.push_back(infer_expression(*entry.value));
                }
            }
            if (!key_types.empty()) {
                key = merge_literal_types(key_types);
            }
            if (!value_types.empty()) {
                value = merge_literal_types(value_types);
            }
            return Type::map(key, value);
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
            std::vector<Type> elements;
            elements.reserve(set->elements.size());
            for (const auto& item : set->elements) {
                elements.push_back(infer_expression(*item));
            }
            if (!elements.empty()) {
                element = merge_literal_types(elements);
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
        if (iterable.kind == TypeKind::Tuple) {
            return tuple_element_fallback(iterable);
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
        std::string callee = callable_target_name(call.callee.get());
        if (callee == "typeof") {
            if (call.implicit) {
                diagnostic(call, "Function `typeof` must use `()` unless it is marked @escaping");
            }
            if (call.arguments.size() != 1) {
                diagnostic(call, "typeof expects exactly 1 argument");
                return Type::primitive(TypeKind::String);
            }
            const Expression* value = call.arguments.front().value.get();
            if (auto* ident = dynamic_cast<const IdentifierExpression*>(value)) {
                if (result_.source_modules.contains(ident->name)) {
                    return Type::primitive(TypeKind::String);
                }
                if (const Symbol* symbol = result_.symbols.resolve(ident->name);
                    symbol != nullptr &&
                    (symbol->kind == SymbolKind::Function ||
                     symbol->kind == SymbolKind::Namespace ||
                     symbol->kind == SymbolKind::Struct ||
                     symbol->kind == SymbolKind::Interface ||
                     !symbol->callable_target.empty())) {
                    return Type::primitive(TypeKind::String);
                }
            }
            if (auto* member = dynamic_cast<const MemberExpression*>(value)) {
                const std::string name = dotted_name(member);
                if (io_callable_target(name).has_value()) {
                    return Type::primitive(TypeKind::String);
                }
                if (const Symbol* symbol = result_.symbols.resolve_global(name);
                    symbol != nullptr &&
                    (symbol->kind == SymbolKind::Function ||
                     symbol->kind == SymbolKind::Namespace ||
                     symbol->kind == SymbolKind::Struct ||
                     symbol->kind == SymbolKind::Interface)) {
                    return Type::primitive(TypeKind::String);
                }
            }
            if (value != nullptr) {
                infer_expression(*value);
            }
            return Type::primitive(TypeKind::String);
        }
        for (const auto& arg : call.arguments) {
            if (arg.value) {
                infer_expression(*arg.value);
            }
        }
        if (auto* lambda = dynamic_cast<const FunctionExpression*>(call.callee.get())) {
            validate_inline_function_call(*lambda, call);
            return Type::any();
        }
        if (callee == "bytecode" || callee == "bytecodeVoid") {
            if (call.implicit) {
                diagnostic(call, "Function `" + callee + "` must use `()` unless it is marked @escaping");
            }
            validate_bytecode_intrinsic_call(call, callee == "bytecodeVoid");
            return callee == "bytecode" ? Type::any() : Type::void_type();
        }
        if (callee == "dir") {
            if (call.implicit) {
                diagnostic(call, "Function `dir` must use `()` unless it is marked @escaping");
            }
            if (call.arguments.size() > 1) {
                diagnostic(call, "dir expects 0 or 1 argument(s)");
            }
            return Type::list(Type::primitive(TypeKind::String));
        }
        if (is_io_callable(callee)) {
            if (call.implicit) {
                diagnostic(call, "Function `" + callee + "` must use `()` unless it is marked @escaping");
            }
            return io_call_type(callee);
        }
        if (callee == "System.out.print" || callee == "System.out.printLn") {
            if (call.implicit) {
                diagnostic(call, "Function `" + callee + "` must use `()` unless it is marked @escaping");
            }
            return Type::void_type();
        }
        if (const FunctionExpression* lambda = resolve_lambda(callee)) {
            validate_inline_function_call(*lambda, call);
            return Type::any();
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
        if (is_collection_callback_method(callee)) {
            validate_collection_callback_method(callee, call);
        }
        if (call.implicit && !symbol->escaping) {
            diagnostic(call, "Function `" + callee + "` must use `()` unless it is marked @escaping");
        }
        validate_call_argument_types(*symbol, call, false, std::nullopt);
        return symbol->type;
    }

    void validate_struct_constructor_call(const Symbol& symbol, const CallExpression& call) {
        if (symbol.constructor_method) {
            Symbol ctor_symbol;
            ctor_symbol.kind = SymbolKind::Function;
            ctor_symbol.name = symbol.name + ".init";
            ctor_symbol.parameters = symbol.parameters;
            if (!call_match_score(ctor_symbol, call, false).has_value()) {
                diagnostic(call, "No constructor overload of " + symbol.name + " matches the provided arguments");
                return;
            }
            validate_call_argument_types(ctor_symbol, call, false, std::nullopt);
            return;
        }
        std::size_t positional_count = 0;
        std::unordered_set<std::string> seen_keywords;
        std::vector<bool> assigned(symbol.fields.size(), false);
        for (const CallArgument& arg : call.arguments) {
            if (arg.name.empty()) {
                positional_count++;
                continue;
            }
            if (!seen_keywords.insert(arg.name).second) {
                SemanticDiagnostic diag;
                diag.message = "Duplicate keyword argument: " + arg.name;
                diag.range = arg.range;
                result_.diagnostics.push_back(std::move(diag));
                continue;
            }
            bool found = false;
            for (std::size_t i = 0; i < symbol.fields.size(); i++) {
                if (symbol.fields[i].name == arg.name) {
                    found = true;
                    if (i < positional_count) {
                        SemanticDiagnostic diag;
                        diag.message = "Constructor field `" + arg.name + "` for `" + symbol.name +
                                       "` was already assigned positionally";
                        diag.range = arg.range;
                        result_.diagnostics.push_back(std::move(diag));
                    } else {
                        assigned[i] = true;
                    }
                    Type value_type = arg.value ? infer_expression(*arg.value) : Type::primitive(TypeKind::Null);
                    if (!semantic_is_assignable(symbol.fields[i].type, value_type)) {
                        SemanticDiagnostic diag;
                        diag.message = "Constructor argument for field `" + symbol.fields[i].name + "` on `" +
                                       symbol.name + "` has type " + type_to_string(value_type) + ", expected " +
                                       type_to_string(symbol.fields[i].type);
                        diag.range = arg.range;
                        result_.diagnostics.push_back(std::move(diag));
                    }
                    break;
                }
            }
            if (!found) {
                SemanticDiagnostic diag;
                diag.message = "Unknown constructor field `" + arg.name + "` for `" + symbol.name + "`";
                diag.range = arg.range;
                result_.diagnostics.push_back(std::move(diag));
            }
        }
        if (positional_count > symbol.fields.size()) {
            diagnostic(call, "Struct constructor `" + symbol.name + "` expects at most " +
                             std::to_string(symbol.fields.size()) + " argument(s), got " +
                             std::to_string(positional_count));
            return;
        }
        for (std::size_t i = 0; i < positional_count; i++) {
            assigned[i] = true;
            if (!call.arguments[i].name.empty()) {
                continue;
            }
            Type value_type = call.arguments[i].value ? infer_expression(*call.arguments[i].value) : Type::primitive(TypeKind::Null);
            if (!semantic_is_assignable(symbol.fields[i].type, value_type)) {
                SemanticDiagnostic diag;
                diag.message = "Constructor argument for field `" + symbol.fields[i].name + "` on `" +
                               symbol.name + "` has type " + type_to_string(value_type) + ", expected " +
                               type_to_string(symbol.fields[i].type);
                diag.range = call.arguments[i].range;
                result_.diagnostics.push_back(std::move(diag));
            }
        }
        for (std::size_t i = 0; i < symbol.fields.size(); i++) {
            if (!assigned[i] && !symbol.fields[i].has_default) {
                diagnostic(call, "Struct constructor `" + symbol.name + "` is missing required field `" +
                                 symbol.fields[i].name + "`");
            }
        }
    }

    const Symbol* resolve_static_member_call(const MemberExpression& member, const CallExpression& call) {
        const std::string owner = dotted_name(member.object.get());
        const Symbol* owner_symbol = result_.symbols.resolve_global(owner);
        if (owner_symbol != nullptr && owner_symbol->kind == SymbolKind::Struct) {
            std::string method_owner;
            const Symbol* method = find_struct_method(owner_symbol->name, member.member, true, &method_owner);
            if (method != nullptr && method->kind == SymbolKind::Function) {
                if (!can_access_visibility(method_owner, method->visibility)) {
                    diagnostic(call, "Cannot access " + visibility_name(method->visibility) + " static method `" +
                                     member.member + "` on struct " + method_owner);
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
            std::string method_owner;
            const Symbol* method = find_struct_method(object_type.name, member.member, false, &method_owner);
            if (method != nullptr && method->kind == SymbolKind::Function) {
                if (!can_access_visibility(method_owner, method->visibility)) {
                    diagnostic(call, "Cannot access " + visibility_name(method->visibility) + " method `" +
                                     member.member + "` on struct " + method_owner);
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
                if (receiver_type.has_value() && !semantic_is_assignable(parameter.type, *receiver_type)) {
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
            if (parameter != nullptr && !semantic_is_assignable(parameter->type, arg_type)) {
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
            return symbol->kind == SymbolKind::Function ? Type::function() : symbol->type;
        }
        if (io_callable_target(name).has_value()) {
            return Type::function();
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
        std::string field_owner;
        if (const StructFieldSymbol* field = find_struct_field(object_type.name, member.member, &field_owner)) {
            if (!can_access_visibility(field_owner, field->visibility)) {
                diagnostic(member, "Cannot access " + visibility_name(field->visibility) + " field `" +
                                   member.member + "` on struct " + field_owner);
                return Type::unknown();
            }
            return field->type;
        }
        std::string property_owner;
        if (const Symbol* property = find_struct_method(object_type.name, member.member, false, &property_owner);
            property != nullptr &&
            property->kind == SymbolKind::Function &&
            property->property_method &&
            !property->static_method) {
            if (!can_access_visibility(property_owner, property->visibility)) {
                diagnostic(member, "Cannot access " + visibility_name(property->visibility) + " property `" +
                                   member.member + "` on struct " + property_owner);
                return Type::unknown();
            }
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

    std::string resolve_function_reference(const Expression& expr) const {
        if (auto* fn = dynamic_cast<const FunctionExpression*>(&expr)) {
            return fn->generated_name;
        }
        if (auto* ident = dynamic_cast<const IdentifierExpression*>(&expr)) {
            if (const Symbol* local = result_.symbols.resolve(ident->name);
                local != nullptr && local->kind == SymbolKind::Variable && !local->callable_target.empty()) {
                return local->callable_target;
            }
            if (const Symbol* symbol = result_.symbols.resolve(ident->name);
                symbol != nullptr && symbol->kind == SymbolKind::Function) {
                return ident->name;
            }
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(&expr)) {
            const std::string name = dotted_name(member);
            if (const Symbol* symbol = result_.symbols.resolve_global(name);
                symbol != nullptr && symbol->kind == SymbolKind::Function) {
                return name;
            }
            if (std::optional<std::string> io = io_callable_target(name)) {
                return *io;
            }
        }
        return "";
    }

    std::string callable_target_name(const Expression* expr) const {
        if (expr != nullptr) {
            if (auto target = resolve_function_reference(*expr); !target.empty()) {
                return target;
            }
        }
        return dotted_name(expr);
    }

    void analyze_function_expression(const FunctionExpression& fn) {
        if (analyzed_lambdas_.contains(fn.generated_name)) {
            return;
        }
        analyzed_lambdas_.insert(fn.generated_name);
        lambdas_[fn.generated_name] = &fn;
        in_function_++;
        Type previous_return = current_return_type_;
        current_return_type_ = Type::any();
        result_.symbols.push_scope();
        for (const Parameter& parameter : fn.parameters) {
            Symbol symbol;
            symbol.kind = SymbolKind::Variable;
            symbol.name = parameter.name;
            symbol.type = parameter.type ? resolve_type_ref(*parameter.type) : Type::any();
            symbol.immutable = true;
            result_.symbols.declare(std::move(symbol));
        }
        if (fn.body) {
            for (const auto& statement : fn.body->statements) {
                analyze_statement(*statement);
            }
        }
        result_.symbols.pop_scope();
        current_return_type_ = previous_return;
        in_function_--;
    }

    void validate_inline_function_call(const FunctionExpression& fn, const CallExpression& call) {
        if (call.arguments.size() > fn.parameters.size()) {
            diagnostic(call, "Too many positional arguments for inline function");
        }
    }

    bool is_collection_callback_method(const std::string& name) const {
        return name == "List.filter" || name == "List.map" || name == "List.reduce" ||
               name == "Vector.filter" || name == "Vector.map" || name == "Vector.reduce";
    }

    const FunctionExpression* resolve_lambda(const std::string& name) const {
        auto it = lambdas_.find(name);
        return it == lambdas_.end() ? nullptr : it->second;
    }

    std::size_t callback_parameter_count(const Expression& callback) const {
        if (auto* fn = dynamic_cast<const FunctionExpression*>(&callback)) {
            return fn->parameters.size();
        }
        const std::string target = resolve_function_reference(callback);
        if (const FunctionExpression* lambda = resolve_lambda(target)) {
            return lambda->parameters.size();
        }
        if (!target.empty()) {
            auto overload_it = result_.function_overloads.find(target);
            if (overload_it != result_.function_overloads.end() && !overload_it->second.empty()) {
                return overload_it->second.front().parameters.size();
            }
            if (const Symbol* symbol = result_.symbols.resolve_global(target);
                symbol != nullptr && symbol->kind == SymbolKind::Function) {
                return symbol->parameters.size();
            }
        }
        return 0;
    }

    void validate_collection_callback_method(const std::string& callee, const CallExpression& call) {
        if (call.arguments.empty() || call.arguments.front().value == nullptr) {
            diagnostic(call, callee + " requires a callback");
            return;
        }
        const Expression& callback = *call.arguments.front().value;
        const std::string target = resolve_function_reference(callback);
        if (target.empty()) {
            diagnostic(call, callee + " callback must be a named or inline function");
            return;
        }
        const std::size_t arity = callback_parameter_count(callback);
        if ((callee == "List.filter" || callee == "List.map" || callee == "Vector.filter" || callee == "Vector.map")) {
            if (arity < 1 || arity > 2) {
                diagnostic(call, callee + " callback must take 1 or 2 parameters");
            }
        } else {
            if (arity < 2 || arity > 3) {
                diagnostic(call, callee + " callback must take 2 or 3 parameters");
            }
        }
    }

    SemanticResult result_;
    std::unordered_map<std::string, std::size_t> overload_counts_;
    std::unordered_map<std::string, const TypeAliasDeclaration*> type_alias_declarations_;
    std::unordered_map<std::string, const StructDeclaration*> struct_declarations_;
    std::unordered_map<std::string, const InterfaceDeclaration*> interface_declarations_;
    std::unordered_set<std::string> explicit_exports_;
    std::unordered_map<std::string, SourceRange> export_ranges_;
    std::unordered_set<std::string> exportable_symbols_;
    std::unordered_map<std::string, const FunctionExpression*> lambdas_;
    std::unordered_set<std::string> analyzed_lambdas_;
    std::string entry_function_name_;
    std::string current_struct_name_;
    bool current_method_static_ = false;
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
