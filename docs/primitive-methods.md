# Primitive Methods

Axiom loads primitive extension modules from `stdlib/` by default. Each module defines a namespace with high-level functions whose first parameter is `self`. The compiler maps member calls on runtime primitive values to those functions.

```axiom
let text = "Hello!"

IO.Out.printLn(text.toUpperCase())
IO.Out.printLn(text.length())
```

The call above lowers as a function call to `String.toUpperCase(self: String)` with `text` passed as `self`.

## Rules

- Primitive methods are available when the default standard library is enabled.
- `--no-stdlib` disables these methods unless equivalent modules are imported through another path.
- Method lookup is type-directed. A `String` receiver searches `String.<method>`, an `Int` receiver searches `Int.<method>`, and so on.
- The compiler reports `Unknown method ... on <Type>` when the receiver type is known and no matching method exists.
- Mutating collection/vector/matrix methods return the updated value. Assign the result when the caller needs the mutation to persist.

```axiom
let values = [1, 2]
values = values.push(3)
```

## String

Defined in `stdlib/String.ax`.

```axiom
text.length() -> Int
text.toUpperCase() -> String
text.toLowerCase() -> String
text.trim() -> String
text.find(needle: String) -> Int
text.substring(start: Int) -> String
text.split(separator: String) -> List<String>
text.concat(other: String) -> String
text.equals(other: String) -> Bool
text.toString() -> String
```

## Int

Defined in `stdlib/Int.ax`.

```axiom
value.abs() -> Int
value.toFloat() -> Float
value.toBool() -> Bool
value.toString() -> String
```

## Float

Defined in `stdlib/Float.ax`.

```axiom
value.abs() -> Float
value.round() -> Float
value.floor() -> Float
value.ceil() -> Float
value.sqrt() -> Float
value.toInt() -> Int
value.toBool() -> Bool
value.toString() -> String
value.isNaN() -> Bool
value.isInf() -> Bool
```

## Bool

Defined in `stdlib/Bool.ax`.

```axiom
value.not() -> Bool
value.toInt() -> Int
value.toFloat() -> Float
value.toString() -> String
```

## List

Defined in `stdlib/List.ax`.

```axiom
values.length() -> Int
values.clone() -> List<Any>
values.push(value: Any) -> List<Any>
values.pop() -> Any
values.clear() -> List<Any>
values.reverse() -> List<Any>
values.sort() -> List<Any>
values.get(index: Int) -> Any
values.set(index: Int, value: Any) -> List<Any>
values.slice(start: Int) -> List<Any>
values.concat(other: List<Any>) -> List<Any>
values.find(value: Any) -> Int
```

## Map

Defined in `stdlib/Map.ax`.

```axiom
map.has(key: String) -> Bool
map.get(key: String) -> Any
map.set(key: String, value: Any) -> Map<String, Any>
map.delete(key: String) -> Map<String, Any>
map.keys() -> List<String>
map.values() -> List<Any>
map.entries() -> List<Any>
map.merge(other: Map<String, Any>) -> Map<String, Any>
```

## Set

Defined in `stdlib/Set.ax`.

```axiom
set.add(value: Any) -> Set<Any>
set.has(value: Any) -> Bool
set.delete(value: Any) -> Set<Any>
set.union(other: Set<Any>) -> Set<Any>
set.intersect(other: Set<Any>) -> Set<Any>
set.difference(other: Set<Any>) -> Set<Any>
set.symmetricDifference(other: Set<Any>) -> Set<Any>
```

## Vector

Defined in `stdlib/Vector.ax`.

```axiom
vector.length() -> Int
vector.push(value: Float) -> Vector
vector.get(index: Int) -> Float
vector.set(index: Int, value: Float) -> Vector
vector.add(other: Vector) -> Vector
vector.subtract(other: Vector) -> Vector
vector.scale(factor: Float) -> Vector
vector.dot(other: Vector) -> Float
vector.cross(other: Vector) -> Vector
vector.magnitude() -> Float
vector.normalize() -> Vector
vector.distance(other: Vector) -> Float
vector.lerp(other: Vector, amount: Float) -> Vector
vector.angle(other: Vector) -> Float
vector.project(other: Vector) -> Vector
vector.reflect(normal: Vector) -> Vector
```

## Matrix

Defined in `stdlib/Matrix.ax`.

```axiom
matrix.rows() -> Int
matrix.cols() -> Int
matrix.get(index: Int) -> Float
matrix.set(index: Int, value: Float) -> Matrix
matrix.add(other: Matrix) -> Matrix
matrix.subtract(other: Matrix) -> Matrix
matrix.multiply(other: Matrix) -> Matrix
matrix.scale(factor: Float) -> Matrix
matrix.transpose() -> Matrix
matrix.determinant() -> Float
matrix.inverse() -> Matrix
matrix.rank() -> Int
matrix.trace() -> Float
matrix.rref() -> Matrix
```

## Error

Defined in `stdlib/Error.ax`.

```axiom
err.type() -> String
err.message() -> String
err.is(kind: String) -> Bool
```

## Defining More Primitive Methods

Add a function to the matching stdlib namespace. The first parameter must be named `self` and must have the receiver type.

```axiom
module String

namespace String {
    fn shout(self: String): String {
        ret bytecode("STR_CONCAT", bytecode("STR_UPPER", self), "!")
    }
}
```

With the module loaded, callers can use:

```axiom
let text = "hello"
IO.Out.printLn(text.shout())
```
