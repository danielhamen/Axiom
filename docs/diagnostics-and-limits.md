# Diagnostics and Current Limits

This page documents what the current compiler checks and where the high-level language intentionally relies on Axiom-IC runtime behavior or bytecode interop.

## Diagnostic Stages

The compiler can report diagnostics from:

- tokenization: invalid characters, unterminated strings, malformed comments;
- parsing: unexpected tokens and malformed declarations/statements;
- import resolution: missing files, module-name mismatches, and import cycles;
- semantic analysis: duplicate declarations, unknown names, bad assignments, invalid calls, and invalid control-flow statements;
- bytecode emission: unsupported lowering paths, invalid bytecode opcodes, and bad operand counts;
- Axiom-IC runtime: VM type checks, immutable slot/field enforcement, missing imports, and instruction-specific failures.

## Common Compile-Time Errors

Immutable reassignment:

```axiom
imm value = 1
value = 2
```

Invalid `break`:

```axiom
break
```

Missing keyword argument:

```axiom
fn f(*, value: Int) -> Int {
    ret value
}

f()
```

Unknown bytecode opcode:

```axiom
bytecode("NOT_AN_OPCODE")
```

Unknown type:

```axiom
let value: MissingType = 1
```

Recursive type alias:

```axiom
typealias A = B
typealias B = A
```

Unknown primitive method:

```axiom
let text = "hello"
text.nope()
```

Immutable struct field assignment:

```axiom
struct Box {
    imm value: Int
}

let box = Box(1)
box.value = 2
```

Missing `@method`:

```axiom
struct Box {
    value: Int

    fn get() -> Int {
        ret self.value
    }
}
```

Non-escaping bare function reference:

```axiom
fn work() -> Int {
    ret 1
}

let value = work
```

## Immutability Model

`imm` applies to local frame slots and immutable struct fields.

```axiom
imm list = [1, 2]
list[0] = 10      // allowed
// list = [3, 4]  // rejected
```

This matches the Axiom-IC `IMM` operation: the slot binding cannot be reassigned, but the value may still be a mutable runtime object.

## Source Overload Limits

Function overloads are resolved by call shape. Type-only overloads are not a stable dispatch mechanism.

```axiom
fn parse(value: String) -> Int { ret 1 }
fn parse(value: Int) -> Int { ret value }
```

Both overloads have one positional argument, so source code should avoid this pattern until type-based overload resolution is added.

## Struct Constructor Limits

Struct construction uses field order under the hood.

```axiom
let user = User(1, "Daniel")
```

Named field construction is supported for plain structs, but constructor behavior is still limited compared with a full object model.

```axiom
struct User {
    id: Int
    name: String

    static fn named(id: Int, name: String) -> User {
        ret User(id, name)
    }
}
```

## `else if`

Use nested `if` inside `else`.

```axiom
if (x < 0) {
    IO.Out.printLn("negative")
} else {
    if (x == 0) {
        IO.Out.printLn("zero")
    } else {
        IO.Out.printLn("positive")
    }
}
```

## Modules vs Namespaces

`module` is compile-time file identity and bytecode module metadata. `namespace` creates runtime namespace values.

```axiom
module Random

fn random(): Float {
    ret bytecode("RAND_RANDOM")
}
```

An imported source module can be qualified with its module name:

```axiom
use <Random>
Random.random()
```

That qualified call is compile-time name resolution; it does not require the source module to declare a runtime `namespace Random`.

## Runtime-Specific Behavior

Some behavior is defined by Axiom-IC rather than the source compiler:

- exact numeric coercions for math instructions;
- runtime visibility enforcement for struct members;
- exception propagation details;
- JSON, SQL, file, regex, vector, and matrix instruction semantics;
- low-level import loading for unresolved bytecode modules.

Consult the Axiom-IC docs for instruction-level behavior.
