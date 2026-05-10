# Bytecode Interop

Axiom exposes the Axiom-IC bytecode surface in two ways:

1. Named callable aliases for bytecode operations.
2. A direct `bytecode` and `bytecodeVoid` escape hatch.

## Callable Operation Aliases

Every operation in `src/bytecode_ops.cpp` receives a lower-camel-case callable name.

Examples:

```axiom
let x = cos(0.0)                 // COS
let y = sqrt(9.0)                // SQRT
let err = errorNew("IO", "bad")  // ERROR_NEW
let has = mapHas(values, "key")  // MAP_HAS
```

If a bytecode operation has an output operand, the callable returns that output. If the argument count exactly matches the bytecode arity, the operation is treated as already having all operands and returns `Void`.

Callable aliases are useful for quick programs and low-level access. Source standard library modules generally prefer `bytecode("OP", ...)` so the opcode is explicit in the wrapper implementation.

## Direct Bytecode Calls

Use `bytecode` when the operation should return an output slot:

```axiom
let value = bytecode("COS", 0.0)
```

Use `bytecodeVoid` when all operands are supplied and no output should be captured:

```axiom
bytecodeVoid("PRINTLN", "hello")
```

The first argument must be a string opcode. The compiler validates that the opcode exists and checks operand count when the bytecode operation has fixed arity.

For operations with an output operand, `bytecode(...)` supplies that output slot automatically. For void-style calls, `bytecodeVoid(...)` emits exactly the operands you provide.

`bytecode("NOP")` is accepted as a compiler pseudo-op and emits no instruction. It returns `null` when used as an expression.

```axiom
fn printTwice(value: String) -> Void {
    bytecodeVoid("PRINTLN", value)
    bytecodeVoid("PRINTLN", value)
}
```

## Standard Library Pattern

Source stdlib modules are regular `.ax` modules that wrap VM instructions.

```axiom
module Random

fn random(): Float {
    ret bytecode("RAND_RANDOM")
}

fn randomInt(min: Int, max: Int): Int {
    ret bytecode("RAND_INT", min, max)
}
```

Callers import and use the module:

```axiom
use <Random>

IO.Out.printLn(Random.randomInt(1, 10))
```

## Supported Bytecode Areas

The operation metadata currently covers these Axiom-IC categories:

- arithmetic
- comparison
- logic
- math
- exception
- literal
- control_flow
- io
- time
- stack
- function
- namespace
- list
- map
- set
- struct
- interface
- vector
- matrix
- string
- regex
- sql
- json
- type
- memory
- random

High-level syntax exists for common language constructs such as functions, structs, interfaces, lists, maps, sets, vectors, matrices, strings, control flow, and exceptions. Less common operations remain available through callable aliases or `bytecode`/`bytecodeVoid`.

## Mapping Names

Opcode strings are uppercase Axiom-IC names:

```axiom
bytecode("JSON_STR_LOAD", text)
```

Callable aliases are lower camel case:

```axiom
jsonStrLoad(text)
```

For exact instruction semantics, operand order, and runtime behavior, see the corresponding Axiom-IC operand documentation.
