# Control Flow

Axiom control flow lowers to Axiom-IC labels and jump instructions.

## `if` and `else`

```axiom
if (score >= 90) {
    IO.Out.printLn("A")
} else {
    IO.Out.printLn("not A")
}
```

`if` conditions are expressions. The emitter lowers branches with generated labels and conditional jumps.

Nested conditionals are supported:

```axiom
if (value < 0) {
    IO.Out.printLn("negative")
} else {
    if (value == 0) {
        IO.Out.printLn("zero")
    } else {
        IO.Out.printLn("positive")
    }
}
```

## `while`

```axiom
let i = 0
while (i < 5) {
    IO.Out.printLn(i)
    i += 1
}
```

`while` lowers to a loop start label, condition check, body, back edge, and exit label.

## `for in`

`for in` iterates over list-like values using generated index slots.

```axiom
for (value in [1, 2, 3]) {
    IO.Out.printLn(value)
}
```

Ranges are commonly used with `for in`.

```axiom
for (i in [0..5]) {
    IO.Out.printLn(i)
}
```

See [Data Structures](data-structures.md) for range syntax.

## `break` and `continue`

```axiom
for (i in [0..10]) {
    if (i == 3) {
        continue
    }

    if (i == 8) {
        break
    }

    IO.Out.printLn(i)
}
```

`break` and `continue` are only valid inside loops. The semantic analyzer reports an error if they appear elsewhere.

## Labels and Gotos

Labels and gotos expose direct bytecode-style control flow.

```axiom
let count = 0

label retry
count += 1
if (count < 3) {
    goto retry
}
```

Use structured control flow when possible. `label` and `goto` are intended for low-level interop, generated code, and bytecode experiments.

## Returns

```axiom
fn classify(value: Int) -> String {
    if (value < 0) {
        ret "negative"
    }

    ret "non-negative"
}
```

`ret` lowers to Axiom-IC `RET` or `RETVAL` depending on whether it has a value.

## Exceptions

Exception control flow is documented in [Errors and Exceptions](errors.md). `try`, `catch`, `finally`, and `throw` lower to Axiom-IC exception instructions.
