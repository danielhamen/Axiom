# Standard Library

The Axiom standard library is made of source modules in `stdlib/` plus a compiler-backed `IO` facade. Source modules can wrap Axiom-IC instructions with `bytecode(...)`, so the standard library can grow without changing the parser for every new VM instruction.

`IO` and primitive extension modules are available by default. Other modules, such as `Math` and `Random`, are imported with `use <...>`.

```axiom
use <Math>
use <Random>

IO.Out.printLn(Math.cos(0.0))
IO.Out.printLn(Random.randomInt(1, 10))
```

Use `--no-stdlib` to disable automatic standard library search paths.

## Primitive Extension Modules

The compiler auto-loads these stdlib modules when the default standard library is enabled:

- `String`
- `Int`
- `Float`
- `Bool`
- `List`
- `Map`
- `Set`
- `Vector`
- `Matrix`
- `Error`
- `JSON`

Each module defines a matching runtime namespace with high-level functions that receive the value as `self`. The compiler maps member calls on primitive values to those functions.

```axiom
let text = "Hello!"
IO.Out.printLn(text.toUpperCase())
IO.Out.printLn(text.length())
```

See [Primitive Methods](primitive-methods.md) for the method catalog.

### Integer Bases And Bits

```axiom
bin(value: Int) -> String
oct(value: Int) -> String
hex(value: Int) -> String
formatInt(value: Int, base: Int) -> String
parseInt(value: String, base: Int) -> Int

value.toBase(base: Int) -> String
value.toBinary() -> String
value.toOctal() -> String
value.toHex() -> String
value.bitCount() -> Int
value.bitLength() -> Int
text.toInt(base: Int = 10) -> Int
```

## IO

`stdlib/IO.ax` exists so `use <IO>` resolves like a normal source module, but the actual functions are recognized by the semantic analyzer and bytecode emitter.

## IO.Out

```axiom
IO.Out.print(value: Any) -> Void
IO.Out.printLn(value: Any) -> Void
IO.Out.println(value: Any) -> Void
```

Bytecode:

- `PRINT`
- `PRINTLN`

## IO.In

```axiom
IO.In.readFile(path: String) -> String
IO.In.fileExists(path: String) -> Boolean
IO.In.readJson(path: String) -> Any
IO.In.parseJson(text: String) -> Any
```

Bytecode:

- `READ_FILE`
- `FILE_EXISTS`
- `JSON_FILE_LOAD`
- `JSON_STR_LOAD`

Interactive stdin is not exposed yet because the current Axiom-IC bytecode surface does not define a stdin read instruction.

## IO.Out Files and JSON

```axiom
IO.Out.writeFile(path: String, value: Any) -> Void
IO.Out.appendFile(path: String, value: Any) -> Void
IO.Out.deleteFile(path: String) -> Void
IO.Out.writeJson(path: String, value: Any) -> Void
IO.Out.toJson(value: Any) -> String
```

Bytecode:

- `WRITE_FILE`
- `APPEND_FILE`
- `DELETE_FILE`
- `JSON_FILE_DUMP`
- `JSON_STR_DUMP`

## Time

```axiom
IO.timeNow() -> Any
IO.sleep(milliseconds: Int) -> Void
```

Bytecode:

- `TIME_NOW`
- `SLEEP`

## JSON

Import:

```axiom
use <JSON>
```

API:

```axiom
JSON.parse(source: String) -> Any
JSON.stringify(value: Any) -> String
JSON.read(path: String) -> Any
JSON.readFile(path: String) -> Any
JSON.write(path: String, value: Any) -> Void
JSON.writeFile(path: String, value: Any) -> Void
JSON.fromString(source: String) -> Any
JSON.toString(value: Any) -> String
```

`parse`/`fromString` lower to `JSON_STR_LOAD`, `stringify`/`toString` lower to `JSON_STR_DUMP`, `read`/`readFile` lower to `JSON_FILE_LOAD`, and `write`/`writeFile` lower to `JSON_FILE_DUMP` through the compiler-backed IO facade.

Example:

```axiom
use <JSON>

let config = JSON.parse("{\"debug\":true}")
let text = JSON.stringify(config)
JSON.write("config.json", config)
let loaded = JSON.read("config.json")
```

## Example

```axiom
IO.Out.print("Axiom ")
IO.Out.printLn("IO")

let exists: Bool = IO.In.fileExists("main.ax")
IO.Out.printLn(exists)
```

## Math

Import:

```axiom
use <Math>
```

`stdlib/Math.ax` is a source module whose functions wrap Axiom-IC math instructions with `bytecode(...)`.

Trigonometry:

```axiom
Math.sin(x: Float) -> Float
Math.cos(x: Float) -> Float
Math.tan(x: Float) -> Float
Math.asin(x: Float) -> Float
Math.acos(x: Float) -> Float
Math.atan(x: Float) -> Float
Math.atan2(x: Float, y: Float) -> Float
Math.sinh(x: Float) -> Float
Math.cosh(x: Float) -> Float
Math.tanh(x: Float) -> Float
Math.sec(x: Float) -> Float
Math.csc(x: Float) -> Float
Math.cot(x: Float) -> Float
```

Logarithms and roots:

```axiom
Math.ln(x: Float) -> Float
Math.log(x: Float, base: Float) -> Float
Math.log2(x: Float) -> Float
Math.log10(x: Float) -> Float
Math.sqrt(x: Float) -> Float
Math.cbrt(x: Float) -> Float
```

Powers and numeric helpers:

```axiom
Math.pow(x: Float, exp: Float) -> Float
Math.exp(x: Float) -> Float
Math.abs(x: Float) -> Float
Math.round(x: Float) -> Float
Math.floor(x: Float) -> Float
Math.ceil(x: Float) -> Float
Math.sign(x: Float) -> Float
Math.min(x: Float, y: Float) -> Float
Math.max(x: Float, y: Float) -> Float
Math.clamp(x: Float, min: Float, max: Float) -> Float
Math.deg2rad(x: Float) -> Float
Math.rad2deg(x: Float) -> Float
Math.hypot(x: Float, y: Float) -> Float
```

Integer helpers:

```axiom
Math.gcd(x: Int, y: Int) -> Int
Math.lcm(x: Int, y: Int) -> Int
```

Imported source module functions are also available unqualified, but qualified calls are clearer for standard library code:

```axiom
use <Math>

IO.Out.printLn(Math.sqrt(9.0))
IO.Out.printLn(sqrt(9.0))
```

## Random

Import:

```axiom
use <Random>
```

Functions:

```axiom
Random.random() -> Float
Random.randomInt(min: Int, max: Int) -> Int
Random.randomRange(min: Float, max: Float) -> Float
```

`Random.randomInt` uses integer bounds because the underlying Axiom-IC `RAND_INT` instruction expects integers.

## Adding Standard Library Modules

Create a source file under `stdlib/` with a matching `module` declaration.

```axiom
// stdlib/MyModule.ax
module MyModule

fn helper(value: Float) -> Float {
    ret bytecode("ABS", value)
}
```

Then import it:

```axiom
use <MyModule>

IO.Out.printLn(MyModule.helper(-3.0))
```

Use `bytecode(...)` for operations that return a value and `bytecodeVoid(...)` for operations where all operands are supplied and no output slot should be captured.
