# Guard

## Block Form

```axiom
guard (user != null) else {
    ret "missing user"
}
```

The parser lowers this to an `if`-style statement with the guard condition and else branch.

## Shorthand Return Form

```axiom
guard (x > 5), "Hi"
```

This parses as:

```axiom
if (x > 5) {
    ret "Hi"
}
```

## Empty Return Form

```axiom
guard (done)
```

This parses as a return without a value when the condition is true.

## Rules

- The condition must be parenthesized.
- Block form requires `else { ... }`.

