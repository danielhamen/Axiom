#pragma once

#include "bytecode_emitter.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace axiom {

struct CompilerDiagnostic {
    std::string file;
    std::string phase;
    std::string code;
    std::string severity = "error";
    std::string message;
    SourceRange range{};
};

struct CompileOptions {
    std::filesystem::path source_path;
    std::vector<std::filesystem::path> import_paths;
    bool include_default_stdlib = true;
};

struct CompileResult {
    std::string bytecode;
    IrModule ir;
    std::vector<CompilerDiagnostic> diagnostics;

    bool ok() const {
        return diagnostics.empty();
    }
};

CompileResult compile_to_bytecode(std::string_view source);
CompileResult compile_file_to_bytecode(const std::filesystem::path& path, CompileOptions options = {});

} // namespace axiom
