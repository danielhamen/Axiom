# Standard Library

The compiler includes the standard library import paths by default. Use `--no-stdlib` to disable default standard library discovery.

## Modules

Current standard library modules:

- `Bool`
- `Error`
- `Float`
- `IO`
- `Int`
- `JSON`
- `List`
- `Map`
- `Math`
- `Matrix`
- `Random`
- `Set`
- `String`
- `Vector`

## IO

`IO` is a compiler-provided facade. The module file exists so `use <IO>` resolves consistently.

Known IO callables include:

- `IO.Out.print(value)`
- `IO.Out.printLn(value)`
- `IO.Out.println(value)`
- `IO.In.readFile(path)`
- `IO.In.fileExists(path)`
- `IO.In.readJson(path)`
- `IO.In.parseJson(source)`
- `IO.Out.writeFile(path, value)`
- `IO.Out.appendFile(path, value)`
- `IO.Out.deleteFile(path)`
- `IO.Out.writeJson(path, value)`
- `IO.Out.toJson(value)`
- `IO.timeNow()`
- `IO.sleep(value)`

## JSON

`JSON` is the high-level facade for the Axiom-IC JSON bytecode instructions.

```axiom
use <JSON>

let value = JSON.parse("{\"name\":\"Axiom\"}")
let text = JSON.stringify(value)

JSON.write("data.json", value)
let loaded = JSON.read("data.json")
```

Known JSON callables:

- `JSON.parse(source: String): Any`
- `JSON.stringify(value: Any): String`
- `JSON.read(path: String): Any`
- `JSON.readFile(path: String): Any`
- `JSON.write(path: String, value: Any): Void`
- `JSON.writeFile(path: String, value: Any): Void`
- `JSON.fromString(source: String): Any`
- `JSON.toString(value: Any): String`

## Primitive Methods

Primitive extension methods are defined in their matching modules:

- `String` methods on string values
- `Int` methods on integer values
- `Float` methods on float values
- `Bool` methods on boolean values
- collection, vector, matrix, map, set, and error methods on their matching values

## Math and Random

`Math` exports numeric bytecode wrappers using `Number` for arguments and return values where the bytecode accepts numeric input.

`Random` exports:

- `random(): Float`
- `randomInt(min: Int, max: Int): Int`
- `randomRange(min: Number, max: Number): Number`
