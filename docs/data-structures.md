# Data Structures

Axiom provides high-level literals and operations for the collection and math value types exposed by Axiom-IC.

## Lists

```axiom
let values: List<Int> = [1, 2, 3]
let first = values[0]
values[1] = 10
```

List literals lower to `LIST_NEW` and element population. Index reads and writes lower to list get/set operations when the receiver is typed or inferred as a list.

List callback helpers are available as methods:

```axiom
let evens = [0..10].filter((x, idx) => { ret (x % 2) == 0 })
let doubled = evens.map((x) => { ret x * 2 })
let total = doubled.reduce((acc, x) => { ret acc + x }, 0)
```

Bytecode helper aliases are also available:

```axiom
let values = listNew()
listPush(values, 1)
listPush(values, 2)
IO.Out.printLn(listLen(values))
```

Common list bytecode operations include `LIST_PUSH`, `LIST_POP`, `LIST_GET`, `LIST_SET`, `LIST_LEN`, `LIST_SLICE`, `LIST_SORT`, `LIST_MAP`, `LIST_FILTER`, and `LIST_REDUCE`.

## Ranges

Ranges produce lists of integers.

```axiom
let exclusive = [0..5]        // 0, 1, 2, 3, 4
let inclusive = [0...5]       // 0, 1, 2, 3, 4, 5
let stepped = [0..10::2]      // 0, 2, 4, 6, 8
let steppedIncl = [0...10::2] // 0, 2, 4, 6, 8, 10
let descending = [5..0::-1]   // 5, 4, 3, 2, 1
```

Forms:

- `[n..m]`: from `n` to `m`, excluding `m`.
- `[n...m]`: from `n` to `m`, including `m`.
- `[n..m::s]`: exclusive range with step `s`.
- `[n...m::s]`: inclusive range with step `s`.

Negative steps create descending ranges. A zero step creates an empty range.

## Maps

```axiom
let ages: Map<String, Int> = { "ada": 36, "grace": 85 }
let explicit = map { "name": "Axiom" }

IO.Out.printLn(ages["ada"])
ages["alan"] = 41
```

Map literals lower to `MAP_NEW` and `MAP_SET`. Index reads and writes lower to `MAP_GET` and `MAP_SET` when the receiver is known as a map.

Helper aliases:

```axiom
let hasAda = mapHas(ages, "ada")
let keys = mapKeys(ages)
let values = mapValues(ages)
```

## Sets

```axiom
let tags: Set<String> = set { "compiler", "bytecode" }
setAdd(tags, "docs")
IO.Out.printLn(setHas(tags, "docs"))
```

Set literals lower to `SET_NEW` plus insertion operations. Set helper aliases map directly to Axiom-IC set instructions, including `setAdd`, `setDelete`, `setHas`, `setUnion`, `setIntersect`, `setDifference`, and `setSymmetricDiff`.

## Vectors

```axiom
let a: Vector = vec [1.0, 0.0, 0.0]
let b: Vector = vec [0.0, 1.0, 0.0]

let dot = vecDot(a, b)
let cross = vecCross(a, b)
```

Vector literals lower to `VEC_NEW`. Use bytecode helper aliases for math operations such as `vecAdd`, `vecSub`, `vecScale`, `vecDot`, `vecCross`, `vecMag`, `vecNorm`, `vecDistance`, `vecLerp`, `vecAngle`, `vecProject`, and `vecReflect`.

Vectors also support `filter`, `map`, and `reduce` with inline or named callbacks.

## Matrices

```axiom
let identity: Matrix = mat [[1.0, 0.0], [0.0, 1.0]]
let rows = matRows(identity)
let det = matDet(identity)
```

Matrix literals lower to `MAT_NEW`. Use helper aliases for `matAdd`, `matSub`, `matMul`, `matScale`, `matTranspose`, `matDet`, `matInv`, `matRank`, `matTrace`, `matRref`, `matSolve`, and related Axiom-IC operations.

## Strings

```axiom
let greeting = "Hello, " + "Axiom"
let length = strLen(greeting)
let lower = strLower(greeting)
```

When either side of `+` is typed as `String`, the emitter lowers the operation to `STR_CONCAT`. Other string operations are available through bytecode helper aliases such as `strLen`, `strEq`, `strFind`, `strReplace`, `strSplit`, `strJoin`, `strTrim`, `strUpper`, and `strLower`.

## Indexing

```axiom
let item = list[0]
list[0] = 99

let value = map["key"]
map["key"] = "value"

let component = vector[0]
vector[0] = 1.0
```

The compiler chooses the bytecode operation based on known receiver type where possible. If type information is missing, add an annotation or use the explicit bytecode helper alias.

## Mutability

`imm` protects the local binding slot, not the internal contents of a container or struct value.

```axiom
imm values = [1, 2, 3]
values[0] = 10      // allowed: mutates the list
// values = [4, 5]  // error: reassigns the immutable slot
```
