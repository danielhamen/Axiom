# Axiom Language Documentation

Axiom is a high-level language that compiles into Axiom-IC bytecode. The current compiler includes a tokenizer, parser, AST, semantic analysis, type system, symbol table, intermediate representation, import resolver, and bytecode emitter.

## Documents

- [Language Reference](language.md): syntax, declarations, expressions, types, control flow, functions, structs, interfaces, and errors.
- [Modules and Imports](modules-and-imports.md): `module`, `use <...>`, source imports, bytecode category imports, and bytecode module imports.
- [Standard Library](standard-library.md): default `IO` facade and compiler-provided bytecode-backed helpers.
- [Compiler Pipeline](compiler-pipeline.md): how source is tokenized, parsed, validated, lowered to IR, and emitted as Axiom-IC bytecode.
- [Bytecode Interop](bytecode-interop.md): calling Axiom-IC instructions directly from high-level code.
- [CLI](cli.md): running, checking, dumping bytecode, and selecting the Axiom-IC runner.

## Quick Example

```axiom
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

Compile:

```sh
./build/axiom examples/module_import.ax -o build/module_import.aic
```
