#include "compiler.hpp"

#include "bytecode_ops.hpp"
#include "semantic.hpp"
#include "verifier.hpp"

#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace axiom {

namespace {

std::string read_file(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("Unable to open source file: " + path.string());
    }

    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

std::unordered_set<std::string> bytecode_categories() {
    std::unordered_set<std::string> categories;
    for (const BytecodeOpInfo& op : bytecode_operations()) {
        categories.insert(std::string(op.category));
    }
    return categories;
}

bool is_bytecode_category(const std::string& name) {
    static const std::unordered_set<std::string> categories = bytecode_categories();
    return categories.contains(name);
}

std::vector<std::string> import_segments(const std::string& name) {
    std::vector<std::string> segments;
    std::string current;
    for (char ch : name) {
        if (ch == '/' || ch == '\\' || ch == '.') {
            if (!current.empty()) {
                segments.push_back(current);
                current.clear();
            }
            continue;
        }
        current += ch;
    }
    if (!current.empty()) {
        segments.push_back(std::move(current));
    }
    return segments;
}

std::filesystem::path import_path_from_segments(std::vector<std::string> segments) {
    std::filesystem::path path;
    for (const std::string& segment : segments) {
        path /= segment;
    }
    path.replace_extension(".ax");
    return path;
}

std::vector<std::filesystem::path> import_relative_paths(const std::string& name) {
    std::vector<std::filesystem::path> paths;
    std::vector<std::string> segments = import_segments(name);
    if (segments.empty()) {
        return paths;
    }
    paths.push_back(import_path_from_segments(segments));
    return paths;
}

std::optional<std::filesystem::path> resolve_exact_relative_path(const std::filesystem::path& base,
                                                                 const std::filesystem::path& relative) {
    std::filesystem::path current = base;
    for (const std::filesystem::path& part : relative) {
        if (part.empty() || part == ".") {
            continue;
        }
        if (!std::filesystem::exists(current) || !std::filesystem::is_directory(current)) {
            return std::nullopt;
        }
        bool found = false;
        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(current)) {
            if (entry.path().filename().string() == part.string()) {
                current = entry.path();
                found = true;
                break;
            }
        }
        if (!found) {
            return std::nullopt;
        }
    }
    if (std::filesystem::exists(current) && std::filesystem::is_regular_file(current)) {
        return std::filesystem::weakly_canonical(current);
    }
    return std::nullopt;
}

void add_unique_path(std::vector<std::filesystem::path>& paths,
                     std::unordered_set<std::string>& seen,
                     std::filesystem::path path) {
    if (path.empty()) {
        return;
    }
    path = path.lexically_normal();
    if (seen.insert(path.string()).second) {
        paths.push_back(std::move(path));
    }
}

std::vector<std::filesystem::path> build_import_paths(const CompileOptions& options,
                                                      const std::filesystem::path& importer_dir) {
    std::vector<std::filesystem::path> paths;
    std::unordered_set<std::string> seen;
    add_unique_path(paths, seen, importer_dir);
    for (const std::filesystem::path& path : options.import_paths) {
        add_unique_path(paths, seen, path);
    }
    if (options.include_default_stdlib) {
        if (!options.source_path.empty()) {
            std::filesystem::path root_dir = options.source_path.parent_path();
            add_unique_path(paths, seen, root_dir / "stdlib");
        }
        const std::filesystem::path cwd = std::filesystem::current_path();
        add_unique_path(paths, seen, cwd / "stdlib");
        add_unique_path(paths, seen, cwd / "axiom" / "stdlib");
        add_unique_path(paths, seen, cwd.parent_path() / "stdlib");
    }
    return paths;
}

std::optional<std::filesystem::path> resolve_source_import(const std::string& name,
                                                           const std::filesystem::path& importer_dir,
                                                           const CompileOptions& options) {
    if (is_bytecode_category(name)) {
        return std::nullopt;
    }

    const std::vector<std::filesystem::path> relative_paths = import_relative_paths(name);
    const std::vector<std::filesystem::path> search_paths = build_import_paths(options, importer_dir);
    for (const std::filesystem::path& base : search_paths) {
        for (const std::filesystem::path& relative : relative_paths) {
            if (std::optional<std::filesystem::path> candidate = resolve_exact_relative_path(base, relative)) {
                return candidate;
            }
        }
    }
    return std::nullopt;
}

const ModuleDeclaration* find_module_declaration(const Program& program) {
    for (const auto& declaration : program.declarations) {
        if (auto* module = dynamic_cast<ModuleDeclaration*>(declaration.get())) {
            return module;
        }
    }
    return nullptr;
}

bool include_imported_declaration(const Statement& statement) {
    return dynamic_cast<const UseDeclaration*>(&statement) != nullptr ||
           dynamic_cast<const TypeAliasDeclaration*>(&statement) != nullptr ||
           dynamic_cast<const VariableDeclaration*>(&statement) != nullptr ||
           dynamic_cast<const FunctionDeclaration*>(&statement) != nullptr ||
           dynamic_cast<const StructDeclaration*>(&statement) != nullptr ||
           dynamic_cast<const InterfaceDeclaration*>(&statement) != nullptr ||
           dynamic_cast<const NamespaceDeclaration*>(&statement) != nullptr;
}

std::string exportable_name(const Statement& statement) {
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

std::unordered_set<std::string> explicit_exports(const Program& program) {
    std::unordered_set<std::string> exports;
    for (const auto& declaration : program.declarations) {
        if (auto* exported = dynamic_cast<ExportDeclaration*>(declaration.get())) {
            exports.insert(exported->symbol);
        }
    }
    return exports;
}

bool declaration_is_exported(const Statement& statement, const std::unordered_set<std::string>& exports) {
    const std::string name = exportable_name(statement);
    return !name.empty() && exports.contains(name);
}

void stamp_expression(Expression* expression, const std::string& file);
void stamp_statement(Statement* statement, const std::string& file);

void stamp_range(SourceRange& range, const std::string& file) {
    range.file = file;
}

void stamp_type_ref(TypeRef& type, const std::string& file) {
    stamp_range(type.range, file);
    for (TypeRef& member : type.union_members) {
        stamp_type_ref(member, file);
    }
    for (TypeRef& argument : type.generic_arguments) {
        stamp_type_ref(argument, file);
    }
}

void stamp_decorators(std::vector<Decorator>& decorators, const std::string& file) {
    for (Decorator& decorator : decorators) {
        stamp_range(decorator.range, file);
    }
}

void stamp_documentation(Documentation& documentation, const std::string& file) {
    stamp_range(documentation.range, file);
    for (DocumentationTag& tag : documentation.tags) {
        stamp_range(tag.range, file);
    }
}

void stamp_parameter(Parameter& parameter, const std::string& file) {
    stamp_range(parameter.range, file);
    if (parameter.type.has_value()) {
        stamp_type_ref(*parameter.type, file);
    }
    stamp_expression(parameter.default_value.get(), file);
}

void stamp_function(FunctionDeclaration& fn, const std::string& file) {
    stamp_range(fn.range, file);
    stamp_decorators(fn.decorators, file);
    stamp_documentation(fn.documentation, file);
    for (Parameter& parameter : fn.parameters) {
        stamp_parameter(parameter, file);
    }
    if (fn.return_type.has_value()) {
        stamp_type_ref(*fn.return_type, file);
    }
    stamp_statement(fn.body.get(), file);
}

void stamp_struct_method(StructMethod& method, const std::string& file) {
    stamp_range(method.range, file);
    if (method.function) {
        stamp_function(*method.function, file);
    }
}

void stamp_interface_method(InterfaceMethod& method, const std::string& file) {
    stamp_range(method.range, file);
    stamp_documentation(method.documentation, file);
    for (Parameter& parameter : method.parameters) {
        stamp_parameter(parameter, file);
    }
    if (method.return_type.has_value()) {
        stamp_type_ref(*method.return_type, file);
    }
}

void stamp_statement(Statement* statement, const std::string& file) {
    if (statement == nullptr) {
        return;
    }
    stamp_range(statement->range, file);

    if (auto* module = dynamic_cast<ModuleDeclaration*>(statement)) {
        stamp_decorators(module->decorators, file);
        stamp_documentation(module->documentation, file);
    } else if (auto* alias = dynamic_cast<TypeAliasDeclaration*>(statement)) {
        stamp_decorators(alias->decorators, file);
        stamp_documentation(alias->documentation, file);
        stamp_type_ref(alias->target, file);
    } else if (auto* ns = dynamic_cast<NamespaceDeclaration*>(statement)) {
        stamp_decorators(ns->decorators, file);
        stamp_documentation(ns->documentation, file);
        for (auto& declaration : ns->declarations) {
            stamp_statement(declaration.get(), file);
        }
    } else if (auto* variable = dynamic_cast<VariableDeclaration*>(statement)) {
        stamp_decorators(variable->decorators, file);
        stamp_documentation(variable->documentation, file);
        if (variable->type.has_value()) {
            stamp_type_ref(*variable->type, file);
        }
        stamp_expression(variable->initializer.get(), file);
    } else if (auto* fn = dynamic_cast<FunctionDeclaration*>(statement)) {
        stamp_function(*fn, file);
    } else if (auto* st = dynamic_cast<StructDeclaration*>(statement)) {
        stamp_decorators(st->decorators, file);
        stamp_documentation(st->documentation, file);
        if (st->parent.has_value()) {
            stamp_type_ref(*st->parent, file);
        }
        for (TypeRef& interface : st->interfaces) {
            stamp_type_ref(interface, file);
        }
        for (auto& field : st->fields) {
            stamp_range(field->range, file);
            stamp_documentation(field->documentation, file);
            if (field->type.has_value()) {
                stamp_type_ref(*field->type, file);
            }
            stamp_expression(field->default_value.get(), file);
        }
        for (auto& method : st->methods) {
            stamp_struct_method(*method, file);
        }
    } else if (auto* iface = dynamic_cast<InterfaceDeclaration*>(statement)) {
        stamp_decorators(iface->decorators, file);
        stamp_documentation(iface->documentation, file);
        for (auto& method : iface->methods) {
            stamp_interface_method(*method, file);
        }
    } else if (auto* block = dynamic_cast<BlockStatement*>(statement)) {
        for (auto& child : block->statements) {
            stamp_statement(child.get(), file);
        }
    } else if (auto* ret = dynamic_cast<ReturnStatement*>(statement)) {
        stamp_expression(ret->value.get(), file);
    } else if (auto* loop = dynamic_cast<ForInStatement*>(statement)) {
        stamp_expression(loop->iterable.get(), file);
        stamp_statement(loop->body.get(), file);
        stamp_statement(loop->else_branch.get(), file);
    } else if (auto* branch = dynamic_cast<IfStatement*>(statement)) {
        stamp_expression(branch->condition.get(), file);
        stamp_statement(branch->then_branch.get(), file);
        stamp_statement(branch->else_branch.get(), file);
    } else if (auto* loop = dynamic_cast<WhileStatement*>(statement)) {
        stamp_expression(loop->condition.get(), file);
        stamp_statement(loop->body.get(), file);
        stamp_statement(loop->else_branch.get(), file);
    } else if (auto* loop = dynamic_cast<DoWhileStatement*>(statement)) {
        stamp_statement(loop->body.get(), file);
        stamp_expression(loop->condition.get(), file);
        stamp_statement(loop->else_branch.get(), file);
    } else if (auto* thrown = dynamic_cast<ThrowStatement*>(statement)) {
        stamp_expression(thrown->value.get(), file);
    } else if (auto* handled = dynamic_cast<TryStatement*>(statement)) {
        stamp_statement(handled->body.get(), file);
        stamp_statement(handled->catch_body.get(), file);
        stamp_statement(handled->finally_body.get(), file);
    } else if (auto* expr = dynamic_cast<ExpressionStatement*>(statement)) {
        stamp_expression(expr->expression.get(), file);
    }
}

void stamp_expression(Expression* expression, const std::string& file) {
    if (expression == nullptr) {
        return;
    }
    stamp_range(expression->range, file);

    if (auto* unary = dynamic_cast<UnaryExpression*>(expression)) {
        stamp_range(unary->op.range, file);
        stamp_expression(unary->operand.get(), file);
    } else if (auto* binary = dynamic_cast<BinaryExpression*>(expression)) {
        stamp_range(binary->op.range, file);
        stamp_expression(binary->left.get(), file);
        stamp_expression(binary->right.get(), file);
    } else if (auto* assignment = dynamic_cast<AssignmentExpression*>(expression)) {
        stamp_range(assignment->op.range, file);
        stamp_expression(assignment->target.get(), file);
        stamp_expression(assignment->value.get(), file);
    } else if (auto* call = dynamic_cast<CallExpression*>(expression)) {
        stamp_expression(call->callee.get(), file);
        for (CallArgument& argument : call->arguments) {
            stamp_range(argument.range, file);
            stamp_expression(argument.value.get(), file);
        }
    } else if (auto* fn = dynamic_cast<FunctionExpression*>(expression)) {
        for (Parameter& parameter : fn->parameters) {
            stamp_parameter(parameter, file);
        }
        stamp_statement(fn->body.get(), file);
    } else if (auto* member = dynamic_cast<MemberExpression*>(expression)) {
        stamp_expression(member->object.get(), file);
    } else if (auto* index = dynamic_cast<IndexExpression*>(expression)) {
        stamp_expression(index->object.get(), file);
        stamp_expression(index->index.get(), file);
    } else if (auto* list = dynamic_cast<ListExpression*>(expression)) {
        for (auto& element : list->elements) {
            stamp_expression(element.get(), file);
        }
        stamp_expression(list->generator_iterable.get(), file);
        stamp_expression(list->generator_filter.get(), file);
    } else if (auto* map = dynamic_cast<MapExpression*>(expression)) {
        for (MapEntry& entry : map->entries) {
            stamp_range(entry.range, file);
            stamp_expression(entry.key.get(), file);
            stamp_expression(entry.value.get(), file);
        }
        stamp_expression(map->generator_iterable.get(), file);
        stamp_expression(map->generator_filter.get(), file);
    } else if (auto* set = dynamic_cast<SetExpression*>(expression)) {
        for (auto& element : set->elements) {
            stamp_expression(element.get(), file);
        }
        stamp_expression(set->generator_iterable.get(), file);
        stamp_expression(set->generator_filter.get(), file);
    } else if (auto* vector = dynamic_cast<VectorExpression*>(expression)) {
        for (auto& element : vector->elements) {
            stamp_expression(element.get(), file);
        }
        stamp_expression(vector->generator_iterable.get(), file);
        stamp_expression(vector->generator_filter.get(), file);
    } else if (auto* matrix = dynamic_cast<MatrixExpression*>(expression)) {
        for (auto& row : matrix->rows) {
            stamp_expression(row.get(), file);
        }
        stamp_expression(matrix->generator_iterable.get(), file);
        stamp_expression(matrix->generator_filter.get(), file);
    } else if (auto* range = dynamic_cast<RangeExpression*>(expression)) {
        stamp_expression(range->start.get(), file);
        stamp_expression(range->end.get(), file);
        stamp_expression(range->step.get(), file);
    } else if (auto* literal = dynamic_cast<LiteralExpression*>(expression)) {
        stamp_range(literal->token.range, file);
    }
}

void stamp_program(Program& program, const std::filesystem::path& path) {
    const std::string file = path.string();
    stamp_range(program.range, file);
    for (auto& declaration : program.declarations) {
        stamp_statement(declaration.get(), file);
    }
}

std::string diagnostic_file(const SourceRange& range, std::string fallback = {}) {
    return range.file.empty() ? std::move(fallback) : range.file;
}

CompilerDiagnostic make_diagnostic(std::string file,
                                   std::string phase,
                                   std::string message,
                                   SourceRange range,
                                   std::string code = {},
                                   std::string severity = "error") {
    CompilerDiagnostic diag;
    diag.file = std::move(file);
    diag.phase = std::move(phase);
    diag.code = std::move(code);
    diag.severity = std::move(severity);
    diag.message = std::move(message);
    diag.range = std::move(range);
    return diag;
}

const std::vector<std::string>& default_stdlib_modules() {
    static const std::vector<std::string> modules{
        "String",
        "Int",
        "Float",
        "Bool",
        "List",
        "Map",
        "Set",
        "Vector",
        "Matrix",
        "Error",
        "JSON",
    };
    return modules;
}

std::string declaration_symbol_name(const Statement& declaration) {
    if (const auto* variable = dynamic_cast<const VariableDeclaration*>(&declaration)) return variable->name;
    if (const auto* function = dynamic_cast<const FunctionDeclaration*>(&declaration)) return function->name;
    if (const auto* type_alias = dynamic_cast<const TypeAliasDeclaration*>(&declaration)) return type_alias->name;
    if (const auto* name_space = dynamic_cast<const NamespaceDeclaration*>(&declaration)) return name_space->name;
    if (const auto* structure = dynamic_cast<const StructDeclaration*>(&declaration)) return structure->name;
    if (const auto* interface = dynamic_cast<const InterfaceDeclaration*>(&declaration)) return interface->name;
    return "";
}

class SourceImportResolver {
public:
    SourceImportResolver(CompileOptions options, CompileResult& result)
        : options_(std::move(options)), result_(result) {}

    std::optional<Program> resolve_root(const std::filesystem::path& path) {
        Program combined;
        if (!load_file(std::filesystem::weakly_canonical(path), true, combined)) {
            return std::nullopt;
        }
        if (options_.include_default_stdlib) {
            load_default_stdlib_modules(path.parent_path(), combined);
            if (!result_.ok()) {
                return std::nullopt;
            }
        }
        return combined;
    }

private:
    void load_default_stdlib_modules(const std::filesystem::path& root_dir, Program& combined) {
        loading_default_stdlib_ = true;
        for (const std::string& module : default_stdlib_modules()) {
            std::optional<std::filesystem::path> import_path = resolve_source_import(module, root_dir, options_);
            if (!import_path.has_value()) {
                continue;
            }
            if (!load_file(*import_path, false, combined)) {
                loading_default_stdlib_ = false;
                return;
            }
        }
        loading_default_stdlib_ = false;
    }

    bool load_file(const std::filesystem::path& path, bool root, Program& combined) {
        const std::string key = path.string();
        if (!active_.insert(key).second) {
            diagnostic(path, "import", "Source import cycle detected at: " + path.string());
            return false;
        }
        if (!loaded_.insert(key).second) {
            active_.erase(key);
            return true;
        }

        std::string source;
        try {
            source = read_file(path);
        } catch (const std::exception& ex) {
            diagnostic(path, "import", ex.what());
            active_.erase(key);
            return false;
        }

        ParseResult parsed = parse(source);
        stamp_program(parsed.ast, path);
        append_parse_diagnostics(path, parsed);
        if (!parsed.ok()) {
            active_.erase(key);
            return false;
        }

        validate_module(path, root, parsed.ast);
        const std::unordered_set<std::string> exports = explicit_exports(parsed.ast);
        if (root) {
            for (const auto& declaration : parsed.ast.declarations) {
                if (declaration) {
                    const std::string name = declaration_symbol_name(*declaration);
                    if (!name.empty()) {
                        root_symbols_.insert(name);
                    }
                }
            }
        }

        const std::filesystem::path importer_dir = path.parent_path();
        for (const auto& declaration : parsed.ast.declarations) {
            auto* use = dynamic_cast<UseDeclaration*>(declaration.get());
            if (use == nullptr) {
                continue;
            }
            std::optional<std::filesystem::path> import_path =
                resolve_source_import(use->module, importer_dir, options_);
            if (!import_path.has_value()) {
                continue;
            }
            use->source_resolved = true;
            if (!load_file(*import_path, false, combined)) {
                active_.erase(key);
                return false;
            }
        }

        for (auto& declaration : parsed.ast.declarations) {
            if (dynamic_cast<ModuleDeclaration*>(declaration.get())) {
                if (root) {
                    combined.declarations.push_back(std::move(declaration));
                }
                continue;
            }
            if (!root) {
                if (dynamic_cast<UseDeclaration*>(declaration.get())) {
                    combined.declarations.push_back(std::move(declaration));
                    continue;
                }
                if (!include_imported_declaration(*declaration) ||
                    !declaration_is_exported(*declaration, exports)) {
                    continue;
                }
                const std::string name = declaration_symbol_name(*declaration);
                if (loading_default_stdlib_ && !name.empty() && root_symbols_.contains(name)) {
                    continue;
                }
            }
            combined.declarations.push_back(std::move(declaration));
        }

        active_.erase(key);
        return result_.ok();
    }

    void validate_module(const std::filesystem::path& path, bool root, const Program& program) {
        const ModuleDeclaration* module = find_module_declaration(program);
        if (!root && module == nullptr) {
            diagnostic(path, "import", "Imported source file must declare `module " + path.stem().string() + "`");
            return;
        }
        if (module != nullptr && module->name != path.stem().string()) {
            diagnostic(path, "import", "Module declaration `module " + module->name +
                                        "` must match source file stem `" + path.stem().string() + "`");
        }
    }

    void append_parse_diagnostics(const std::filesystem::path& path, const ParseResult& parsed) {
        for (const TokenizeDiagnostic& diag : parsed.tokenize_diagnostics) {
            result_.diagnostics.push_back(make_diagnostic(
                diagnostic_file(diag.range, path.string()),
                "tokenize",
                diag.message,
                diag.range));
        }
        for (const ParseDiagnostic& diag : parsed.parse_diagnostics) {
            result_.diagnostics.push_back(make_diagnostic(
                diagnostic_file(diag.range, path.string()),
                "parse",
                diag.message,
                diag.range));
        }
    }

    void diagnostic(const std::filesystem::path& path, std::string phase, std::string message) {
        result_.diagnostics.push_back(make_diagnostic(path.string(), std::move(phase), std::move(message), {}));
    }

    CompileOptions options_;
    CompileResult& result_;
    std::unordered_set<std::string> loaded_;
    std::unordered_set<std::string> active_;
    std::unordered_set<std::string> root_symbols_;
    bool loading_default_stdlib_ = false;
};

void append_parse_diagnostics(CompileResult& out, const ParseResult& parsed) {
    for (const TokenizeDiagnostic& diag : parsed.tokenize_diagnostics) {
        out.diagnostics.push_back(make_diagnostic(diagnostic_file(diag.range), "tokenize", diag.message, diag.range));
    }
    for (const ParseDiagnostic& diag : parsed.parse_diagnostics) {
        out.diagnostics.push_back(make_diagnostic(diagnostic_file(diag.range), "parse", diag.message, diag.range));
    }
}

CompileResult compile_program(Program& program, CompileResult out) {
    VerificationResult verified = verify_program(program);
    for (const VerificationDiagnostic& diag : verified.diagnostics) {
        out.diagnostics.push_back(make_diagnostic(diagnostic_file(diag.range),
                                                  "verify",
                                                  diag.message,
                                                  diag.range,
                                                  diag.code,
                                                  diag.severity));
    }
    if (!out.ok()) {
        return out;
    }

    SemanticResult semantics = analyze_semantics(program);
    for (const SemanticDiagnostic& diag : semantics.diagnostics) {
        out.diagnostics.push_back(make_diagnostic(diagnostic_file(diag.range), "semantic", diag.message, diag.range));
    }
    if (!out.ok()) {
        return out;
    }

    EmitResult emitted = emit_bytecode(program, semantics);
    for (const EmitDiagnostic& diag : emitted.diagnostics) {
        out.diagnostics.push_back(make_diagnostic(diagnostic_file(diag.range), "emit", diag.message, diag.range));
    }
    out.bytecode = std::move(emitted.bytecode);
    out.ir = std::move(emitted.module);
    return out;
}

} // namespace

CompileResult compile_to_bytecode(std::string_view source) {
    CompileResult out;

    ParseResult parsed = parse(source);
    append_parse_diagnostics(out, parsed);
    if (!out.ok()) {
        return out;
    }

    return compile_program(parsed.ast, std::move(out));
}

CompileResult compile_file_to_bytecode(const std::filesystem::path& path, CompileOptions options) {
    CompileResult out;
    options.source_path = path;

    if (!std::filesystem::exists(path)) {
        out.diagnostics.push_back(make_diagnostic(
            path.string(),
            "import",
            "Source file does not exist: " + path.string(),
            {}));
        return out;
    }

    SourceImportResolver resolver(std::move(options), out);
    std::optional<Program> program = resolver.resolve_root(path);
    if (!out.ok() || !program.has_value()) {
        return out;
    }

    VerificationResult verified = verify_program(*program);
    for (const VerificationDiagnostic& diag : verified.diagnostics) {
        out.diagnostics.push_back(make_diagnostic(diagnostic_file(diag.range),
                                                  "verify",
                                                  diag.message,
                                                  diag.range,
                                                  diag.code,
                                                  diag.severity));
    }
    if (!out.ok()) {
        return out;
    }

    SemanticResult semantics = analyze_semantics(*program);
    for (const SemanticDiagnostic& diag : semantics.diagnostics) {
        out.diagnostics.push_back(make_diagnostic(diagnostic_file(diag.range), "semantic", diag.message, diag.range));
    }
    if (!out.ok()) {
        return out;
    }

    EmitResult emitted = emit_bytecode(*program, semantics);
    for (const EmitDiagnostic& diag : emitted.diagnostics) {
        out.diagnostics.push_back(make_diagnostic(diagnostic_file(diag.range), "emit", diag.message, diag.range));
    }
    out.bytecode = std::move(emitted.bytecode);
    out.ir = std::move(emitted.module);
    return out;
}

} // namespace axiom
