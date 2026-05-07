#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace axiom {

struct BytecodeOpInfo {
    std::string_view name;
    std::optional<std::size_t> arity;
    std::string_view category;
};

std::span<const BytecodeOpInfo> bytecode_operations();
const BytecodeOpInfo* find_bytecode_operation(std::string_view name);
const BytecodeOpInfo* find_bytecode_callable(std::string_view name);
std::string bytecode_callable_name(std::string_view opcode);

} // namespace axiom
