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

## Escaping Calls

Functions marked `@escaping` may be called without parentheses:

```axiom
@escaping
fn tick(label: String = "tick") {
    IO.Out.printLn(label)
}

tick "now"
tick()
```

Non-escaping functions must be called with parentheses.

## Lowering

Functions lower to Axiom-IC `.fn` definitions. Parameters are loaded with `ARG_GET`, `ARG_GET_DEFAULT`, `KWARG_GET`, or `KWARG_GET_DEFAULT`, then marked immutable with `IMM`.

Compiler-provided standard-library functions that map directly to one bytecode
operation are declared with `@lower` and an ellipsis body:

```axiom
@lower
fn sleep(seconds: Number): Void ...
```

`@lower` functions must use `...` instead of a wrapper body. Calls are lowered by
the compiler using the registered bytecode mapping for that function.
