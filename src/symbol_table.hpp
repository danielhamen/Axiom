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
    bool has_default = false;
    Visibility visibility = Visibility::Public;
    bool omit_dir = false;
};

struct Symbol {
    SymbolKind kind = SymbolKind::Variable;
    std::string name;
    std::string emitted_name;
    std::string callable_target;
    Type type = Type::unknown();
    bool immutable = false;
    bool static_method = false;
    bool property_method = false;
    bool constructor_method = false;
    bool operator_method = false;
    bool escaping = false;
    bool deferred = false;
    bool entry = false;
    bool lowered = false;
    bool omit_dir = false;
    bool exported = false;
    Visibility visibility = Visibility::Public;
    std::vector<ParameterSymbol> parameters;
    std::vector<StructFieldSymbol> fields;
    std::string constructor_emitted_name;
    std::string parent_struct;
    std::vector<std::string> interfaces;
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
