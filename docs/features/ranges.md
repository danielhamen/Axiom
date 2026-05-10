# Ranges

Ranges are expressions that lower to list construction.

## Syntax

```axiom
[n..m]
[n...m]
[n..m::s]
[n...m::s]
```

## Semantics

- `n..m` creates values from `n` to `m`, excluding `m`.
- `n...m` creates values from `n` to `m`, including `m`.
- `::s` supplies a step.
- Positive and negative steps are supported by emitted control flow.
- A step of zero produces an empty range list.

## Examples

```axiom
let a = [0..3]      // [0, 1, 2]
let b = [0...3]     // [0, 1, 2, 3]
let c = [0..10::2]  // [0, 2, 4, 6, 8]
```

