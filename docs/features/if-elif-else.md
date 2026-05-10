# If / Elif / Else

## Syntax

```axiom
if (condition) {
    // statements
} elif (otherCondition) {
    // statements
} else {
    // statements
}
```

`elif` is parsed as an `else` branch containing another `if`.

## Rules

- Conditions must be parenthesized.
- Branch bodies must use braces.
- `elif` must follow `if` or another `elif`; a standalone `elif` is a parse error.
- `else` may contain a block, `if`, or `elif`.

## Lowering

Conditionals lower to labels and conditional jumps in emitted bytecode.

