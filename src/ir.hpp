#pragma once

#include "tokenizer.hpp"

#include <set>
#include <string>
#include <vector>

namespace axiom {

struct IrInstruction {
    std::string label;
    std::string opcode;
    std::vector<std::string> operands;
    SourceRange source_range{};
    bool has_source_range = false;
};

struct IrDocumentationTag {
    std::string name;
    std::string subject;
    std::string type;
    std::string text;
};

struct IrDocumentation {
    std::string summary;
    std::string details;
    std::vector<IrDocumentationTag> tags;

    bool empty() const {
        return summary.empty() && details.empty() && tags.empty();
    }
};

struct IrFunction {
    std::string name;
    bool entry = false;
    IrDocumentation documentation;
    std::vector<IrInstruction> instructions;
};

struct IrModule {
    std::string module_name;
    std::set<std::string> imports;
    std::set<std::string> module_imports;
    std::set<std::string> exports;
    std::vector<IrFunction> functions;
};

std::string render_ir_module(const IrModule& module);

} // namespace axiom
