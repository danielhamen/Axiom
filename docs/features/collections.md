# Collections

## Lists

```axiom
let values = [1, 2, 3]
```

List literals support multiline formatting and comma-separated elements.

Lists also support generator syntax:

```axiom
let squares = [(i * i) for i in [0..10]]
let evenSquares = [(i * i) for i in [0..10] if ((i % 2) == 0)]
```

List extension methods are provided by `stdlib/List.ax`:

- `length(): Int`
- `clone(): List<Any>`
- `push(value: Any): List<Any>`
- `pop(): Any`
- `fill(count: Int, value: Any): List<Any>`
- `insert(index: Int, value: Any): List<Any>`
- `erase(index: Int): List<Any>`
- `clear(): List<Any>`
- `reverse(): List<Any>`
- `sort(): List<Any>`
- `get(index: Int): Any`
- `set(index: Int, value: Any): List<Any>`
- `slice(start: Int): List<Any>`
- `concat(other: List<Any>): List<Any>`
- `find(value: Any): Int`
- `toSet(): Set<Any>`
- `toVector(): Vector`
- `toMatrix(rows: Int, cols: Int): Matrix`

Mutating list methods must be called on mutable local bindings.

## Maps

```axiom
let table = map {
    "name": "Axiom",
    "version": 1
}
```

Map keys are represented as strings in the current high-level type model.

Map extension methods:

- `has(key: String): Bool`
- `get(key: String): Any`
- `set(key: String, value: Any): Map<String, Any>`
- `delete(key: String): Map<String, Any>`
- `keys(): List<String>`
- `values(): List<Any>`
- `entries(): List<Any>`
- `merge(other: Map<String, Any>): Map<String, Any>`
- `toList(): List<Any>`
- `keysSet(): Set<Any>`
- `valuesSet(): Set<Any>`

Maps support generator syntax with one key/value pair:

```axiom
let squares = map {i.toString(): (i * i) for i in [0..8]}
```

## Sets

```axiom
let unique = set {1, 2, 3}
```

Set extension methods:

- `add(value: Any): Set<Any>`
- `has(value: Any): Bool`
- `delete(value: Any): Set<Any>`
- `union(other: Set<Any>): Set<Any>`
- `intersect(other: Set<Any>): Set<Any>`
- `difference(other: Set<Any>): Set<Any>`
- `symmetricDifference(other: Set<Any>): Set<Any>`

Sets support generator syntax:

```axiom
let uniqueSquares = set {(i * i) for i in [0..10]}
```

## Indexing

```axiom
values[0]
table["name"]
```

Indexing lowers to list, vector, or map get operations based on the receiver type.

## Interop

Collection interop is implemented through stdlib extension methods where Axiom-IC exposes the needed primitive operations:

```axiom
let values = [1, 2, 3, 4]
let unique = values.toSet()
let vector = values.toVector()
let matrix = values.toMatrix(2, 2)
```

`Set` currently supports generation from other iterable collections. Direct `Set.toList()` is not exposed because the current bytecode surface does not provide set enumeration.
