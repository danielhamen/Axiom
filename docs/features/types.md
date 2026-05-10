# Types

## Built-In Type Names

The type resolver accepts the following names:

- `Int`, `Integer`
- `Float`, `Double`
- `Number`
- `Bool`, `Boolean`
- `String`, `Str`
- `Null`
- `Void`
- `Any`
- `List`, `Array`
- `Map`, `Dict`, `Dictionary`
- `Set`
- `Vector`, `Vec`
- `Matrix`, `Mat`
- `Error`, `Exception`

User structs and interfaces are also valid type names after declaration/import resolution.

## Number

`Number` is a compiler-level numeric type that accepts both integers and floats.

```axiom
fn scale(x: Number): Number {
    ret x * 2
}

scale(10)
scale(10.5)
```

At bytecode type-hint level, `Number` lowers to `Any` so Axiom-IC does not reject either integer or float values.

## Generics

The parser and type resolver support generic arguments for:

```axiom
List<Int>
Map<String, Any>
Set<String>
```

Generic arguments on unsupported types are semantic errors.

## Optional Marker

The parser accepts `?` after a type:

```axiom
let name: String? = null
```

Optional types accept `null`.

