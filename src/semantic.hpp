#pragma once

#include "symbol_table.hpp"

#include <unordered_map>
#include <set>
#include <string>
#include <vector>

namespace axiom {

struct SemanticDiagnostic {
    std::string message;
    SourceRange range{};
};

struct SemanticResult {
    SymbolTable symbols;
    std::string module_name;
    std::set<std::string> imports;
    std::set<std::string> module_imports;
    std::set<std::string> source_modules;
    std::set<std::string> exports;
    std::unordered_map<std::string, Type> type_aliases;
    std::unordered_map<std::string, std::vector<Symbol>> function_overloads;
    std::vector<SemanticDiagnostic> diagnostics;

    bool ok() const {
        return diagnostics.empty();
    }
};

SemanticResult analyze_semantics(const Program& program);

} // namespace axiom
