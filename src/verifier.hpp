#pragma once

#include "parse.hpp"

#include <string>
#include <vector>

namespace axiom {

struct VerificationDiagnostic {
    std::string code;
    std::string severity = "error";
    std::string message;
    SourceRange range{};
};

struct VerificationResult {
    std::vector<VerificationDiagnostic> diagnostics;

    bool ok() const {
        return diagnostics.empty();
    }
};

VerificationResult verify_program(const Program& program);

} // namespace axiom
