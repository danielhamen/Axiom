# Vectors

## Literal Syntax

```axiom
let v: Vector = vec [1, 2, 3]
```

Vector literals use the `vec` prefix and a bracketed element list. Elements are emitted through Axiom-IC vector operations and are numeric at runtime.

Vectors support generator syntax:

```axiom
let v: Vector = vec [(i * 2) for i in [0..4]]
```

## Methods

Provided by `stdlib/Vector.ax`:

- `length(): Int`
- `push(value: Number): Vector`
- `get(index: Int): Float`
- `set(index: Int, value: Number): Vector`
- `add(other: Vector): Vector`
- `subtract(other: Vector): Vector`
- `scale(factor: Number): Vector`
- `dot(other: Vector): Float`
- `cross(other: Vector): Vector`
- `magnitude(): Float`
- `normalize(): Vector`
- `distance(other: Vector): Float`
- `lerp(other: Vector, amount: Number): Vector`
- `angle(other: Vector): Float`
- `project(other: Vector): Vector`
- `reflect(normal: Vector): Vector`
- `toList(): List<Any>`
- `toSet(): Set<Any>`
- `toMatrix(rows: Int, cols: Int): Matrix`

## Mutability

`push` and `set` mutate the receiver and require a mutable local binding:

```axiom
let v: Vector = vec [1, 2]
v.push(3)

imm fixed: Vector = vec [1, 2]
fixed.push(3) // semantic error
```

Other vector methods return computed values and do not mutate the receiver.

## Runtime Constraints

Some vector operations have data-dependent constraints enforced by Axiom-IC at runtime, such as matching dimensions, 3D-only cross products, and non-zero vectors for normalization/projection/angle.
