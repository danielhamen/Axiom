# Language Reference

## Files

An Axiom file contains top-level declarations and statements. Top-level statements are emitted into the generated `.main` bytecode entry point. Function, struct, interface, module, and import declarations are compile-time declarations.

```axiom
use <math>

let value: Float = cos(0.0)
IO.Out.printLn(value)
```

## Comments

```axiom
// Line comment

/*
   Block comment
*/
```

## Variables and Immutability

Use `let` for mutable local bindings and `imm` for immutable local bindings.

```axiom
let count: Int = 0
count = count + 1

imm locked: Int = 10
// locked = 11    // semantic error and bytecode IMM protection
```

Immutability applies to the local frame slot, not to the object graph. You can mutate a field on a structure stored in an immutable slot, but you cannot reassign the slot itself.

```axiom
struct User {
    name: String
}

imm user = User("Daniel")
user.name = "Axiom"     // allowed
// user = User("Other") // not allowed
```

## Types

Supported type names:

- `Int`, `Integer`
- `Float`, `Double`, `Number`
- `Bool`, `Boolean`
- `String`, `Str`
- `Null`
- `Void`
- `Any`
- `List<T>` or `Array<T>`
- `Map<K, V>`, `Dict<K, V>`, `Dictionary<K, V>`
- `Set<T>`
- `Vector`, `Vec`
- `Matrix`, `Mat`
- `Error`, `Exception`
- struct names
- interface names

Optional types use `?`:

```axiom
let maybeName: String? = null
```

## Literals

```axiom
let integer = 42
let float = 3.14
let string = "hello"
let truthy = true
let empty = null

let list = [1, 2, 3]
let map = { "name": "Axiom", "version": 1 }
let explicitMap = map { "key": "value" }
let setValue = set { 1, 2, 3 }
let vector = vec [1.0, 2.0, 3.0]
let matrix = mat [[1.0, 0.0], [0.0, 1.0]]
let exclusiveRange = [0..10]
let inclusiveRange = [0...10]
let steppedRange = [0..10::2]
let inclusiveSteppedRange = [0...10::2]
```

Ranges are lists of integers:

- `[n..m]` creates `n` to `m` exclusive.
- `[n...m]` creates `n` to `m` inclusive.
- `[n..m::s]` creates `n` to `m` exclusive with step `s`.
- `[n...m::s]` creates `n` to `m` inclusive with step `s`.

Negative steps are supported for descending ranges. A zero step creates an empty range.

## Expressions

Supported operators:

- Arithmetic: `+`, `-`, `*`, `/`, `%`
- Comparison: `==`, `!=`, `<`, `<=`, `>`, `>=`
- Logic: `&&`, `||`, `!`
- Assignment: `=`, `+=`, `-=`, `*=`, `/=`, `%=`
- Range: `..`, `...`, `::`
- Member access: `value.field`
- Index access: `value[index]`
- Calls: `name(arg1, arg2)`

String `+` lowers to `STR_CONCAT` when either side is typed as `String`; numeric `+` lowers to `ADD`.

## Functions

```axiom
fn square(value: Int) -> Int {
    ret value * value
}
```

Parameters are immutable inside the function and are loaded from bytecode arguments. Required positional parameters lower to `ARG_REQUIRE` plus `ARG_GET`; positional defaults lower to `ARG_GET_DEFAULT`.

```axiom
fn round(x: Float = 3.0) -> Float {
    ret x
}

fn round(x: Float) -> Float {
    ret x + 1.0
}
```

A `*` in the parameter list marks all following parameters as keyword-only. Keyword-only required parameters lower to `KWARG_REQUIRE` plus `KWARG_GET`; keyword defaults lower to `KWARG_GET_DEFAULT`.

```axiom
fn mix(x: Float, *, y: Float, z: Float = 3.0) -> Float {
    ret x + y + z
}

IO.Out.printLn(round())
IO.Out.printLn(round(4.5))
IO.Out.printLn(mix(1.0, y: 2.0))
IO.Out.printLn(mix(1.0, y: 2.0, z: 4.0))
```

Calls support positional arguments and keyword arguments with `name: value` syntax. The compiler selects an overload by call shape and emits unique bytecode function names internally when multiple source functions share a name.

The high-level function named `main` is emitted as `axiom_user_main` so it does not collide with the bytecode `.main` entry point.

## Control Flow

```axiom
if (value > 10) {
    IO.Out.printLn("large")
} else {
    IO.Out.printLn("small")
}

while (value < 10) {
    value += 1
}

for (i in [0..5]) {
    IO.Out.printLn(i)
}

for (item in [1, 2, 3]) {
    IO.Out.printLn(item)
}
```

`break` and `continue` are valid inside loops.

Labels and gotos are available for direct bytecode-style control flow:

```axiom
label retry
goto retry
```

## Errors and Exceptions

```axiom
try {
    throw errorNew("IO", "failed")
} catch (err) {
    IO.Out.printLn(errorMessage(err))
} finally {
    IO.Out.printLn("done")
}
```

`try`, `catch`, `finally`, `throw`, and error bytecode calls lower to the Axiom-IC exception category.

## Structs

```axiom
struct Point {
    x: Float
    y: Float

    fn move(dx: Float, dy: Float) -> Point {
        self.x += dx
        self.y += dy
        ret self
    }
}
```

Struct features:

- Fields with optional types and defaults.
- Immutable fields with `imm`.
- `public`, `private`, and `protected` field and method visibility.
- Methods with implicit immutable `self`.
- Static methods with `static fn`.
- Constructors with positional arguments.
- Field access and field assignment.
- Struct extension with `extends`.
- Interface implementation with `implements`.

```axiom
struct Point {
    x: Int
    y: Int

    fn move(dx: Int, dy: Int) -> Point {
        self.x += dx
        self.y += dy
        ret self
    }

    static fn origin() -> Point {
        ret Point(0, 0)
    }
}

let point = Point.origin()
point = point.move(2, 3)
```

Instance methods lower to `STRUCT_DEF_METHOD` and `STRUCT_CALL`; the receiver is loaded with the bytecode `SELF` operation. Static methods lower to `STRUCT_DEF_STATIC_METHOD` and `STRUCT_STATIC_CALL`, and do not receive `self`.

## Interfaces

```axiom
interface Drawable {
    fn draw() -> Void
}

struct Button implements Drawable {
    fn draw() -> Void {
        IO.Out.printLn("button")
    }
}
```

Interfaces currently define method requirements and lower to Axiom-IC interface metadata.

## Namespaces

Namespaces group static functions and values under dot-separated paths.

```axiom
namespace Geometry {
    let caption: String = "point"

    fn unit() -> Point {
        ret Point(1, 1)
    }

    namespace Format {
        fn name() -> String {
            ret "Geometry.Point"
        }
    }
}

let p = Geometry.unit()
IO.Out.printLn(Geometry.caption)
IO.Out.printLn(Geometry.Format.name())
```

Namespaces lower to Axiom-IC namespace values:

- `NAMESPACE_NEW` creates the root namespace.
- `NAMESPACE_ADD` stores namespaced values.
- `NAMESPACE_BIND_FN` binds namespaced functions.
- `NAMESPACE_GET` reads namespaced values.
- `NAMESPACE_CALL` invokes namespaced functions.
