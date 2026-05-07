#include "symbol_table.hpp"

namespace axiom {

void SymbolTable::push_scope() {
    scopes_.emplace_back();
}

void SymbolTable::pop_scope() {
    if (scopes_.size() > 1) {
        scopes_.pop_back();
    }
}

bool SymbolTable::declare(Symbol symbol) {
    auto& scope = scopes_.back();
    const auto [_, inserted] = scope.emplace(symbol.name, std::move(symbol));
    return inserted;
}

Symbol* SymbolTable::resolve(const std::string& name) {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        auto symbol = it->find(name);
        if (symbol != it->end()) {
            return &symbol->second;
        }
    }
    return nullptr;
}

const Symbol* SymbolTable::resolve(const std::string& name) const {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        auto symbol = it->find(name);
        if (symbol != it->end()) {
            return &symbol->second;
        }
    }
    return nullptr;
}

Symbol* SymbolTable::resolve_global(const std::string& name) {
    auto it = scopes_.front().find(name);
    return it == scopes_.front().end() ? nullptr : &it->second;
}

const Symbol* SymbolTable::resolve_global(const std::string& name) const {
    auto it = scopes_.front().find(name);
    return it == scopes_.front().end() ? nullptr : &it->second;
}

const std::vector<std::unordered_map<std::string, Symbol>>& SymbolTable::scopes() const {
    return scopes_;
}

std::string mangle_function_name(const std::string& source_name) {
    return source_name == "main" ? "axiom_user_main" : source_name;
}

} // namespace axiom
