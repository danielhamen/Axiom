# Modules and Imports

## Module Declaration

Axiom uses `module` as the high-level equivalent of Axiom-IC `.module`.

```axiom
module Greeter

fn greeting(name: String) -> String {
    ret "Hello, " + name
}

export greeting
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
use <Math>
use <Greeter>
use <math>
use <lib/utils>
```

The compiler resolves imports in this order:

1. If a matching `.ax` file is found beside the importing file or in configured import paths, the source module is parsed recursively and its declarations are linked into the current compile.
2. If the name is an Axiom-IC opcode category such as `math`, `io`, `list`, or `struct`, it remains a bytecode category import.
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

export greeting
```

The compiler finds `examples/Greeter.ax`, verifies `module Greeter`, parses it, and makes exported declarations such as `greeting` available during semantic analysis and bytecode emission.

Imported module members can be called unqualified or qualified by the module name:

```axiom
use <Greeter>

IO.Out.printLn(greeting("Axiom"))
IO.Out.printLn(Greeter.greeting("Axiom"))
```

Source import cycles are detected and reported. Non-exported declarations remain private to the source module and are not visible to importers.

```axiom
module Greeter

fn greeting(name: String) -> String {
    ret "Hello, " + name
}

fn privateHelper() -> String {
    ret "hidden"
}

export greeting
```

Qualified calls to non-exported source module functions produce a module export diagnostic:

```axiom
use <Greeter>

Greeter.privateHelper() // error: module does not export callable `privateHelper`
```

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

Primitive extension modules are loaded by default when the standard library is enabled. This makes methods such as `value.toString()`, `text.toUpperCase()`, and `list.length()` available without imports.

Other standard library modules are normal source modules and should be imported explicitly:

```axiom
use <Math>
use <Random>

IO.Out.printLn(Math.cos(0.0))
IO.Out.printLn(Random.randomInt(1, 10))
```

The default standard library search path can be disabled with `--no-stdlib`.

When `--no-stdlib` is set, primitive extension methods and `IO` are not loaded unless you provide equivalent modules or compiler-backed calls yourself.

## Import Search Paths

The compiler searches:

1. paths relative to the importing file;
2. paths passed with `-I` or `--import-path`;
3. the default `stdlib` directory, unless `--no-stdlib` is set.

The import path inside angle brackets maps to a source path by appending `.ax`.

```axiom
use <collections/Stack>
```

This can resolve to `collections/Stack.ax` under any active import root.

## Source Modules vs Runtime Namespaces

`module` identifies a source file and emitted bytecode module. `namespace` creates runtime namespace values.

```axiom
module Math

fn cos(x: Float): Float {
    ret bytecode("COS", x)
}
```

`Math.cos(0.0)` after `use <Math>` is resolved by the compiler to the imported function. It does not require the imported file to declare `namespace Math`.

See [Decorators and Exports](decorators-and-exports.md) for explicit `export name` declarations and visibility rules.
