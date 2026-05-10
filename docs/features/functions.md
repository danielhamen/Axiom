# Functions

## Syntax

```axiom
fn name() {
    ret
}

fn add(a: Int, b: Int): Int {
    ret a + b
}
```

Functions use the `fn` keyword. A return type may be written after `:` or `->`.

## Return

```axiom
ret
ret expression
```

`ret` is only valid inside a function. If a function declares a non-`Any` return type, returned values must be assignable to that type.

## Overloads

The compiler stores function overloads by source name. Calls are matched against positional and keyword arguments. When no overload matches, the semantic analyzer reports a call mismatch before bytecode emission.

## Bare Escaping Calls

Functions marked `@escaping` and callable without required arguments may be called by referencing the function name:

```axiom
@escaping
fn tick() {
    ret bytecode("NOP")
}

tick
tick()
```

Non-escaping functions must be called with parentheses.

## Lowering

Functions lower to Axiom-IC `.fn` definitions. Parameters are loaded with `ARG_GET`, `ARG_GET_DEFAULT`, `KWARG_GET`, or `KWARG_GET_DEFAULT`, then marked immutable with `IMM`.

