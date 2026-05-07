# Modules and Imports

## Module Declaration

Axiom uses `module` as the high-level equivalent of Axiom-IC `.module`.

```axiom
module Greeter

fn greeting(name: String) -> String {
    ret "Hello, " + name
}
```

This emits:

```aic
.module Greeter
```

Rules:

- `module` must appear before functions, structs, variables, and statements.
- A source file imported by another source file must declare a module.
- The module name must match the source file stem. `Greeter.ax` must declare `module Greeter`.
- Source import paths are case-sensitive even on case-insensitive filesystems.
- The root file may omit `module`.

## Import Syntax

Use `use <...>` for imports.

```axiom
use <math>
use <Greeter>
use <lib/utils>
```

The compiler resolves imports in this order:

1. If the name is an Axiom-IC opcode category such as `math`, `io`, `list`, or `struct`, it remains a bytecode category import.
2. If a matching `.ax` file is found beside the importing file or in configured import paths, the source module is parsed recursively and its declarations are linked into the current compile.
3. If no source file is found and the name is not an opcode category, the import is emitted as a bytecode module import.

## Source Module Imports

```axiom
// examples/main.ax
use <Greeter>

IO.Out.printLn(greeting("Axiom"))
```

```axiom
// examples/Greeter.ax
module Greeter

fn greeting(name: String) -> String {
    ret "Hello, " + name
}
```

The compiler finds `examples/Greeter.ax`, verifies `module Greeter`, parses it, and makes `greeting` available during semantic analysis and bytecode emission.

Source import cycles are detected and reported.

## Bytecode Category Imports

You can explicitly import bytecode operation categories:

```axiom
use <math>
use <io>
use <list>
```

The emitter also imports required categories automatically when it emits bytecode instructions. Explicit category imports are useful for direct bytecode interop and documentation.

## Bytecode Module Imports

If no source `.ax` file is found, the import is emitted as an Axiom-IC module import:

```axiom
use <ExternalModule>
```

Emits:

```aic
.import ExternalModule
```

For bytecode module imports, Axiom-IC rules apply: the imported `.aic` file must exist, declare a matching `.module`, and export any symbols the importing bytecode needs.

## Standard Library Imports

The compiler includes the standard library search path by default. `IO` is also available without an explicit import:

```axiom
IO.Out.printLn("hello")
```

You may still write `use <IO>`; it resolves to `stdlib/IO.ax`.
