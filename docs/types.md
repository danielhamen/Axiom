# Types

Axiom has a source-level type system that maps high-level annotations to Axiom-IC runtime type names. The compiler uses types for semantic checks, overload shape validation, string concatenation lowering, and `TYPE_HINT` emission.

## Built-In Types

Preferred names:

- `Int`
- `Float`
- `Bool`
- `String`
- `Null`
- `Void`
- `Any`
- `List<T>`
- `Map<K, V>`
- `Set<T>`
- `Vector`
- `Matrix`
- `Error`

Aliases accepted by the compiler:

- `Integer` for `Int`
- `Double` and `Number` for `Float`
- `Boolean` for `Bool`
- `Str` for `String`
- `Array<T>` for `List<T>`
- `Dict<K, V>` and `Dictionary<K, V>` for `Map<K, V>`
- `Vec` for `Vector`
- `Mat` for `Matrix`
- `Exception` for `Error`

Lowercase built-in names are accepted for compatibility, but the standard library and docs use PascalCase.

## Optional Types

Append `?` to allow `null`.

```axiom
let name: String? = null
let userId: Int? = 42
```

Optional types are source-level annotations. They lower to the underlying Axiom-IC type hint where possible.

The current assignability rules also permit `null` broadly for runtime compatibility. Use `?` anyway when `null` is part of the intended API contract.

## Type Aliases

Use `typealias` to introduce a source-level alias for another type.

```axiom
typealias UserId = Int
typealias Names = List<String>

let id: UserId = 42
let names: Names = ["Ada", "Grace"]
```

Aliases are resolved by semantic analysis and are emitted as Axiom-IC `TYPE_ALIAS` instructions.

```aic
TYPE_ALIAS UserId, #~"Integer"
```

Rules:

- `typealias` is valid only at the top level.
- Alias names share the global symbol namespace with structs, interfaces, functions, namespaces, and variables.
- Recursive aliases are rejected.
- Unknown alias targets are reported as unknown types.

## Container Types

```axiom
let values: List<Int> = [1, 2, 3]
let bounds: [Int, Int] = [0, 100]
let lookup: Map<String, Int> = { "one": 1 }
let tags: Set<String> = set { "core", "vm" }
let direction: Vector = vec [1.0, 0.0, 0.0]
let identity: Matrix = mat [[1.0, 0.0], [0.0, 1.0]]
```

The current runtime stores container values dynamically. Generic type arguments document intent and allow the compiler to preserve source type information, but deep container element validation is delegated to explicit bytecode operations such as `LIST_VALIDATE`, `MAP_VALIDATE`, and `SET_VALIDATE` when used.

Bracketed tuple annotations are also supported for fixed-shape list values:

```axiom
let point: [Float, Float] = [1.5, 2.5]
let nameAndAge: [String, Int] = ["Ada", 37]
```

Tuple annotations lower to the existing list runtime representation, so they are primarily a compile-time shape annotation.

## Struct and Interface Types

Struct and interface declarations introduce type names.

```axiom
interface Drawable {
    fn draw() -> Void
}

struct Button implements Drawable {
    label: String

    fn draw() -> Void {
        IO.Out.printLn(self.label)
    }
}

let button: Button = Button("Save")
```

## Type Inference

`let` and `imm` can omit a type annotation when an initializer is present.

```axiom
let count = 1
imm greeting = "hello"
```

Use explicit annotations for public APIs, function parameters, return values, and values that rely on bytecode interop. That gives semantic analysis more information and emits clearer `TYPE_HINT` instructions.

## Type Hints

When a declaration or parameter has a source type, the emitter can lower it to Axiom-IC `TYPE_HINT`.

```axiom
let value: Float = 3.14
```

Representative lowering:

```aic
TYPE_HINT $0 "float"
```

The exact slot number is compiler-generated.

## Assignability

The compiler rejects obvious incompatible assignments when both sides have known source types.

```axiom
let value: Int = 1
// value = "bad"   // semantic error
```

`Any` accepts any value and can be used when a bytecode instruction returns dynamic data.

```axiom
let json: Any = IO.In.parseJson("{\"ok\":true}")
```

## Return Types

Functions default to `Void` when no return type is declared.

```axiom
fn log(value: Any) {
    IO.Out.printLn(value)
}

fn add(a: Int, b: Int) -> Int {
    ret a + b
}
```

Returning a value from a `Void` function or returning a mismatched type from a typed function is reported during semantic analysis when the compiler can determine the mismatch.

## Bytecode Type Names

Source types lower to Axiom-IC type names such as `Integer`, `Float`, `Boolean`, `String`, `List`, `Map`, `Set`, `Vector`, `Matrix`, `Error`, and struct/interface names. See the Axiom-IC docs for runtime validation details.
