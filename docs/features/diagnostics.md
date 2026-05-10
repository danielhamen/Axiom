# Diagnostics

## Diagnostic Phases

The CLI reports diagnostics by phase:

- tokenize
- parse
- semantic
- emit
- runtime

## Parser Diagnostics

The parser reports expected syntax and includes the token found for many `consume` failures.

Common targeted parser diagnostics include:

- `include <Module>` or `import <Module>`: use `use <Module>`
- keyword arguments using `:`: use `=`
- standalone `elif`
- invalid inline `fn` usage
- invalid `use` expression usage

## Semantic Diagnostics

The semantic analyzer validates:

- unknown identifiers and callables
- duplicate local and global symbols
- type mismatches
- return type mismatches
- invalid decorators
- invalid exports
- invalid type aliases
- struct/interface conformance
- wrong method/static method/property usage
- keyword argument mistakes
- immutable binding and immutable field assignment
- mutating data-structure methods on immutable receivers
- unsafe mutating bytecode intrinsics against immutable operands

## Runtime Diagnostics

Some errors depend on runtime values and cannot always be proven statically, such as:

- list/vector/matrix index bounds when the index is not a compile-time constant
- missing map keys
- incompatible vector or matrix dimensions
- invalid math domains
- file IO failures

The Axiom CLI sanitizes Axiom-IC execution failures into `runtime error: ...` messages and removes bytecode opcode/program-counter details from normal user output.

