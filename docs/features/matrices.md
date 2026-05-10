# Matrices

## Literal Syntax

```axiom
let matrix: Matrix = mat [
    [1, 0],
    [0, 1]
]
```

Matrix literals use the `mat` prefix and a bracketed list of row lists. The emitter uses the first row length as the column count.

Matrices support nested generator syntax. This creates a 4 by 8 matrix of random values:

```axiom
use <Random>

let rows = 4
let cols = 8
let matrix: Matrix = mat [
    [Random.randomRange(0, 100) for col in [0..cols]]
    for row in [0..rows]
]
```

## Indexing Model

Matrix bytecode uses flat indexes. For a matrix with `cols` columns:

```text
flat_index = row * cols + col
```

`Matrix.get` and `Matrix.set` currently use flat indexes.

## Methods

Provided by `stdlib/Matrix.ax`:

- `rows(): Int`
- `cols(): Int`
- `get(index: Int): Float`
- `set(index: Int, value: Number): Matrix`
- `add(other: Matrix): Matrix`
- `subtract(other: Matrix): Matrix`
- `multiply(other: Matrix): Matrix`
- `scale(factor: Number): Matrix`
- `transpose(): Matrix`
- `determinant(): Float`
- `inverse(): Matrix`
- `rank(): Int`
- `trace(): Float`
- `rref(): Matrix`
- `length(): Integer`
- `toList(): List<Any>`
- `toSet(): Set<Any>`
- `toVector(): Vector`

## Mutability

`set` mutates the receiver and requires a mutable local binding:

```axiom
let m: Matrix = mat [[0]]
m.set(0, 33)

imm fixed: Matrix = mat [[0]]
fixed.set(0, 33) // semantic error
```

## Runtime Constraints

Matrix dimension compatibility, index bounds, determinant/inverse requirements, and numeric runtime validation are enforced by Axiom-IC. The Axiom CLI sanitizes runtime errors so bytecode program counters and opcode details are not shown by default.
