#pragma once

#include "type_system.hpp"

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace axiom {

enum class SymbolKind {
    Variable,
    Function,
    Struct,
    Interface,
    Namespace,
    TypeAlias,
};

struct ParameterSymbol {
    std::string name;
    Type type = Type::unknown();
    bool has_default = false;
    bool keyword_only = false;
};

struct StructFieldSymbol {
    std::string name;
    Type type = Type::any();
    bool immutable = false;
};

struct Symbol {
    SymbolKind kind = SymbolKind::Variable;
    std::string name;
    std::string emitted_name;
    Type type = Type::unknown();
    bool immutable = false;
    bool static_method = false;
    bool property_method = false;
    bool escaping = false;
    bool exported = false;
    std::vector<ParameterSymbol> parameters;
    std::vector<StructFieldSymbol> fields;
};

class SymbolTable {
public:
    void push_scope();
    void pop_scope();

    bool declare(Symbol symbol);
    Symbol* resolve(const std::string& name);
    const Symbol* resolve(const std::string& name) const;
    Symbol* resolve_global(const std::string& name);
    const Symbol* resolve_global(const std::string& name) const;

    const std::vector<std::unordered_map<std::string, Symbol>>& scopes() const;

private:
    std::vector<std::unordered_map<std::string, Symbol>> scopes_{{}};
};

std::string mangle_function_name(const std::string& source_name);

} // namespace axiom
