#include "compiler.hpp"

#include "bytecode_ops.hpp"
#include "semantic.hpp"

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
           dynamic_cast<const FunctionDeclaration*>(&statement) != nullptr ||
           dynamic_cast<const StructDeclaration*>(&statement) != nullptr ||
           dynamic_cast<const InterfaceDeclaration*>(&statement) != nullptr ||
           dynamic_cast<const NamespaceDeclaration*>(&statement) != nullptr;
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
        return combined;
    }

private:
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
        append_parse_diagnostics(path, parsed);
        if (!parsed.ok()) {
            active_.erase(key);
            return false;
        }

        validate_module(path, root, parsed.ast);

        std::unordered_set<std::string> source_imports;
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
            source_imports.insert(use->module);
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
            if (auto* use = dynamic_cast<UseDeclaration*>(declaration.get());
                use != nullptr && source_imports.contains(use->module)) {
                continue;
            }
            if (!root && !include_imported_declaration(*declaration)) {
                continue;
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
            result_.diagnostics.push_back(CompilerDiagnostic{path.string(), "tokenize", diag.message, diag.range});
        }
        for (const ParseDiagnostic& diag : parsed.parse_diagnostics) {
            result_.diagnostics.push_back(CompilerDiagnostic{path.string(), "parse", diag.message, diag.range});
        }
    }

    void diagnostic(const std::filesystem::path& path, std::string phase, std::string message) {
        result_.diagnostics.push_back(CompilerDiagnostic{path.string(), std::move(phase), std::move(message), {}});
    }

    CompileOptions options_;
    CompileResult& result_;
    std::unordered_set<std::string> loaded_;
    std::unordered_set<std::string> active_;
};

void append_parse_diagnostics(CompileResult& out, const ParseResult& parsed) {
    for (const TokenizeDiagnostic& diag : parsed.tokenize_diagnostics) {
        out.diagnostics.push_back(CompilerDiagnostic{"", "tokenize", diag.message, diag.range});
    }
    for (const ParseDiagnostic& diag : parsed.parse_diagnostics) {
        out.diagnostics.push_back(CompilerDiagnostic{"", "parse", diag.message, diag.range});
    }
}

CompileResult compile_program(Program& program, CompileResult out) {
    SemanticResult semantics = analyze_semantics(program);
    for (const SemanticDiagnostic& diag : semantics.diagnostics) {
        out.diagnostics.push_back(CompilerDiagnostic{"", "semantic", diag.message, diag.range});
    }
    if (!out.ok()) {
        return out;
    }

    EmitResult emitted = emit_bytecode(program, semantics);
    for (const EmitDiagnostic& diag : emitted.diagnostics) {
        out.diagnostics.push_back(CompilerDiagnostic{"", "emit", diag.message, diag.range});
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
        out.diagnostics.push_back(CompilerDiagnostic{
            path.string(),
            "import",
            "Source file does not exist: " + path.string(),
            {},
        });
        return out;
    }

    SourceImportResolver resolver(std::move(options), out);
    std::optional<Program> program = resolver.resolve_root(path);
    if (!out.ok() || !program.has_value()) {
        return out;
    }

    SemanticResult semantics = analyze_semantics(*program);
    for (const SemanticDiagnostic& diag : semantics.diagnostics) {
        out.diagnostics.push_back(CompilerDiagnostic{"", "semantic", diag.message, diag.range});
    }
    if (!out.ok()) {
        return out;
    }

    EmitResult emitted = emit_bytecode(*program, semantics);
    for (const EmitDiagnostic& diag : emitted.diagnostics) {
        out.diagnostics.push_back(CompilerDiagnostic{"", "emit", diag.message, diag.range});
    }
    out.bytecode = std::move(emitted.bytecode);
    out.ir = std::move(emitted.module);
    return out;
}

} // namespace axiom
