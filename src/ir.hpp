#pragma once

#include <set>
#include <string>
#include <vector>

namespace axiom {

struct IrInstruction {
    std::string label;
    std::string opcode;
    std::vector<std::string> operands;
};

struct IrFunction {
    std::string name;
    bool entry = false;
    std::vector<IrInstruction> instructions;
};

struct IrModule {
    std::string module_name;
    std::set<std::string> imports;
    std::set<std::string> module_imports;
    std::vector<IrFunction> functions;
};

std::string render_ir_module(const IrModule& module);

} // namespace axiom
