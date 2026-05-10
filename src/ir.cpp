#include "ir.hpp"

#include <sstream>

namespace axiom {

std::string render_ir_module(const IrModule& module) {
    std::ostringstream out;
    if (!module.module_name.empty()) {
        out << ".module " << module.module_name << "\n";
    }
    for (const std::string& import : module.imports) {
        out << ".import <" << import << ">\n";
    }
    for (const std::string& import : module.module_imports) {
        out << ".import " << import << "\n";
    }
    if (!module.module_name.empty() || !module.imports.empty() || !module.module_imports.empty()) {
        out << "\n";
    }

    for (std::size_t i = 0; i < module.functions.size(); i++) {
        const IrFunction& fn = module.functions[i];
        out << (fn.entry ? ".main" : ".fn " + fn.name) << "\n";
        for (const IrInstruction& ins : fn.instructions) {
            if (!ins.label.empty()) {
                out << ins.label << ":\n";
            }
            if (!ins.opcode.empty()) {
                out << "  " << ins.opcode;
                if (!ins.operands.empty()) {
                    out << " ";
                    for (std::size_t op = 0; op < ins.operands.size(); op++) {
                        if (op > 0) {
                            out << ", ";
                        }
                        out << ins.operands[op];
                    }
                }
                out << "\n";
            }
        }
        if (i + 1 < module.functions.size()) {
            out << "\n";
        }
    }
    if (!module.exports.empty()) {
        if (!module.functions.empty()) {
            out << "\n";
        }
        for (const std::string& symbol : module.exports) {
            out << ".export " << symbol << "\n";
        }
    }
    return out.str();
}

} // namespace axiom
