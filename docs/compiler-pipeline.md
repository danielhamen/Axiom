# Compiler Pipeline

The compiler is organized into small stages so new syntax and bytecode features can be added without rewriting the whole compiler.

## Tokenizer

Files:

- `src/tokenizer.hpp`
- `src/tokenizer.cpp`

The tokenizer produces tokens with source ranges. It supports identifiers, numbers, strings, comments, operators, punctuation, and language keywords such as `module`, `use`, `let`, `imm`, `fn`, `struct`, `interface`, `try`, and `throw`.

## Parser and AST

Files:

- `src/parse.hpp`
- `src/parser.cpp`

The parser produces an AST rooted at `Program`. AST nodes represent declarations, statements, and expressions. The parser is recoverable enough to collect multiple parse diagnostics in one run.

Major AST groups:

- Imports and modules: `UseDeclaration`, `ModuleDeclaration`
- Namespaces: `NamespaceDeclaration`
- Bindings and functions: `VariableDeclaration`, `FunctionDeclaration`, `Parameter`
- Structs and interfaces: `StructDeclaration`, `StructField`, `StructMethod`, `InterfaceDeclaration`, `InterfaceMethod`
- Control flow: `IfStatement`, `WhileStatement`, `ForInStatement`, `BreakStatement`, `ContinueStatement`, `LabelStatement`, `GotoStatement`
- Errors: `ThrowStatement`, `TryStatement`
- Expressions: literals, identifiers, unary, binary, assignment, call, member, index, lists, maps, sets, vectors, matrices, and ranges

## Import Resolution

File:

- `src/compiler.cpp`

`compile_file_to_bytecode` resolves source imports before semantic analysis. It recursively parses imported `.ax` files, validates imported module declarations, detects import cycles, and combines imported declarations with the root program.

Source imports expose only declarations listed by explicit top-level `export name` declarations.

Unresolved non-category imports remain as bytecode module imports.

When the default standard library is enabled, the resolver also loads primitive extension modules from `stdlib/` after the root file. This preserves the root file's `module` position while making namespaces such as `String`, `Int`, and `List` available to semantic analysis and emission.

## Type System

Files:

- `src/type_system.hpp`
- `src/type_system.cpp`

The type system maps source type references to compiler types, checks assignability, and translates types to Axiom-IC type names for `TYPE_HINT`.

## Symbol Table

Files:

- `src/symbol_table.hpp`
- `src/symbol_table.cpp`

The symbol table tracks global and scoped local symbols. It stores symbol kind, type, immutability, function parameters, emitted function names, and struct field metadata.

## Semantic Analysis

Files:

- `src/semantic.hpp`
- `src/semantic.cpp`

Semantic analysis:

- Declares builtins and bytecode intrinsic entry points.
- Collects and resolves top-level `typealias` declarations.
- Validates decorators, including `@escaping`, `@method`, unknown decorators, and invalid decorator targets.
- Validates explicit exports and reports unknown exported symbols.
- Collects global functions, structs, and interfaces.
- Tracks source modules and imported source module declarations.
- Validates unknown type references, alias cycles, function signatures, struct/interface relationships, namespace contents, constructor calls, static vs instance method calls, primitive extension methods, immutable fields, and call argument types.
- Checks duplicate symbols and duplicate struct/interface members.
- Validates local declarations and type assignability.
- Rejects assignment to immutable local bindings.
- Checks return values against function return types.
- Resolves overloads by positional and keyword argument shape.
- Validates loop-only statements such as `break` and `continue`.
- Recognizes compiler-provided `IO` calls.
- Resolves static struct methods and namespace function/value members.
- Resolves source module qualified calls such as `Random.random()`.
- Resolves bytecode callable aliases such as `cos`, `listPush`, and `errorNew`.

## Intermediate Representation

Files:

- `src/ir.hpp`
- `src/ir.cpp`

The IR is a simple bytecode-shaped module:

- `IrModule`: module name, category imports, module imports, and functions
- `IrFunction`: function name, entry flag, and instructions
- `IrInstruction`: optional label, opcode, and operands

The renderer emits `.module`, `.import`, `.main`, `.fn`, labels, and instructions in Axiom-IC text bytecode format.

## Bytecode Emitter

Files:

- `src/bytecode_emitter.hpp`
- `src/bytecode_emitter.cpp`

The bytecode emitter lowers the AST to IR. It allocates local frame slots, emits temporary slots, tracks loop labels, lowers functions and calls, emits type hints, and automatically imports operation categories required by emitted opcodes.

Representative lowering:

- `typealias` emits `TYPE_ALIAS`.
- exported functions emit `.export` directives in rendered Axiom-IC bytecode.
- `imm` local declarations and parameters emit `IMM`.
- typed declarations and parameters emit `TYPE_HINT`.
- functions with defaults emit `ARG_GET_DEFAULT` or `KWARG_GET_DEFAULT`.
- keyword-only parameters emit `KWARG_REQUIRE` and `KWARG_GET`.
- `if`, `while`, `for in`, `break`, `continue`, `label`, and `goto` emit labels and jumps.
- structs emit `STRUCT_DEF_*`, `STRUCT_NEW`, `STRUCT_INIT`, `STRUCT_GET`, `STRUCT_SET`, `STRUCT_CALL`, and `STRUCT_STATIC_CALL`.
- interfaces emit `INTERFACE_*` metadata operations.
- namespaces emit `NAMESPACE_*` operations.
- primitive member calls such as `text.toUpperCase()` emit a call to the matching stdlib extension function with the receiver passed as `self`.
- direct bytecode calls emit the requested opcode after validation.

## Bytecode Operation Metadata

Files:

- `src/bytecode_ops.hpp`
- `src/bytecode_ops.cpp`

This table describes the supported Axiom-IC operations, their operand arity, and their required category. It also maps opcodes to source-level callable names. For example, `COS` maps to `cos`, and `MAP_SET` maps to `mapSet`.
