#include "ir.hpp"

#include <sstream>

namespace axiom {

namespace {

std::string metadata_string(const std::string& value) {
    std::string out = "~\"";
    for (char ch : value) {
        switch (ch) {
            case '\\':
                out += "\\\\";
                break;
            case '"':
                out += "\\\"";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                out += ch;
                break;
        }
    }
    out += '"';
    return out;
}

std::string full_doc_text(const IrDocumentation& documentation) {
    if (documentation.details.empty()) {
        return documentation.summary;
    }
    if (documentation.summary.empty()) {
        return documentation.details;
    }
    return documentation.summary + "\n\n" + documentation.details;
}

void render_function_metadata(std::ostringstream& out, const IrFunction& fn) {
    if (fn.documentation.empty()) {
        return;
    }
    const std::string text = full_doc_text(fn.documentation);
    if (!text.empty()) {
        out << ".meta function " << fn.name << " doc " << metadata_string(text) << "\n";
    }
    for (const IrDocumentationTag& tag : fn.documentation.tags) {
        if (tag.name == "arg") {
            out << ".meta function " << fn.name << " arg "
                << (tag.subject.empty() ? "_" : tag.subject) << " "
                << (tag.type.empty() ? "Any" : tag.type) << " "
                << metadata_string(tag.text) << "\n";
        } else if (tag.name == "returns") {
            out << ".meta function " << fn.name << " returns "
                << (tag.type.empty() ? "Any" : tag.type) << " "
                << metadata_string(tag.text) << "\n";
        } else if (tag.name == "throws") {
            out << ".meta function " << fn.name << " throws "
                << (tag.type.empty() ? "Error" : tag.type) << " "
                << metadata_string(tag.text) << "\n";
        } else if (tag.name == "see") {
            out << ".meta function " << fn.name << " see "
                << (tag.subject.empty() ? "_" : tag.subject) << " "
                << metadata_string(tag.text) << "\n";
        } else {
            out << ".meta function " << fn.name << " tag "
                << (tag.name.empty() ? "note" : tag.name) << " "
                << metadata_string(tag.text) << "\n";
        }
    }
}

} // namespace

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
        render_function_metadata(out, fn);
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
