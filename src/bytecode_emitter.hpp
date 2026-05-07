#pragma once

#include "ir.hpp"
#include "semantic.hpp"

#include <string>
#include <vector>

namespace axiom {

struct EmitDiagnostic {
    std::string message;
    SourceRange range{};
};

struct EmitResult {
    IrModule module;
    std::vector<EmitDiagnostic> diagnostics;
    std::string bytecode;

    bool ok() const {
        return diagnostics.empty();
    }
};

EmitResult emit_bytecode(const Program& program, const SemanticResult& semantics);

} // namespace axiom
