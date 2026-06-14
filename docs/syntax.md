# Lexical Syntax

This page describes the syntax accepted by the current tokenizer and parser. Axiom uses braces, parentheses, semicolon-free statements, and expression syntax that is intentionally close to TypeScript, Java, C#, and Swift.

## Source Files

A source file has the extension `.ax`. A file can contain:

- an optional `module` declaration;
- zero or more `use <...>` imports;
- functions, structs, interfaces, namespaces, variables, and statements.

Top-level statements are emitted into the generated Axiom-IC `.main` entry point. Top-level declarations are collected by semantic analysis before bytecode emission.

```axiom
module App

use <Math>

fn double(x: Float) -> Float {
    ret x * 2.0
}

IO.Out.printLn(double(Math.cos(0.0)))
```

## Comments

Line comments start with `//`.

```axiom
// This is a line comment.
```

Block comments start with `/*` and end with `*/`.

```axiom
/*
   This is a block comment.
*/
```

Documentation comments use `/** ... */` and attach metadata to the next declaration. Recognized tags include `@arg`, `@param`, `@returns`, `@throws`, `@example`, `@see`, `@since`, and `@deprecated`.

## Identifiers

Identifiers name variables, functions, modules, namespaces, structs, fields, methods, interfaces, and labels.

```axiom
let value = 1
fn computeTotal(input: Int) -> Int {
    ret input + value
}
```

Names are case-sensitive. `Float`, `float`, `Random`, and `random` are different identifiers. The documented style uses PascalCase for type names and modules, camelCase for functions and variables, and UPPER_CASE only for raw bytecode opcode strings.

## Keywords

The following words are reserved:

```text
use module typealias export namespace let imm static fn ret struct exception for in and or not is as if elif else do while
match case default guard break continue true false null interface implements extends try catch
finally throw public private protected goto label
```

## Literals

```axiom
let integer = 42
let grouped = 1_000_000
let hex = 0xFF
let binary = 0b1010
let octal = 0o755
let float = 3.14
let string = "hello"
let truth = true
let missing = null
```

String literals use double quotes. Common escapes are handled by the tokenizer and emitted as string immediates in bytecode. Character literals use single quotes and have native `Char` type support.

## Bitwise Operations And Integer Bases

```axiom
let masked = flags & 0xff
let combined = read | write
let toggled = value ^ mask
let inverted = ~value
let high = value << 8
let low = value >> 4

bin(10)                 // "0b1010"
oct(10)                 // "0o12"
hex(255)                // "0xff"
formatInt(35, 36)       // "z"
parseInt("ff", 16)      // 255
255.toBase(16)          // "ff"
"1010".toInt(2)         // 10
15.bitCount()           // 4
16.bitLength()          // 5
```

Formatting and parsing bases must be between 2 and 36. Shift counts must be between 0 and 63.

## Punctuation

Common punctuation:

- `(` `)` for parameter lists, call arguments, and grouped expressions.
- `{` `}` for blocks, struct/interface/namespace bodies, map literals, and set literals.
- `[` `]` for list, vector, matrix, index, and range syntax.
- `,` between parameters, arguments, and collection items.
- `:` between names and types, map keys and values, and keyword call arguments.
- `.` for member access and qualified names.
- `<` `>` for imports and generic type arguments.
- `->` or `:` for function return types.
- `*` inside a function parameter list to start keyword-only parameters.
- `@` before decorators.
- `...` as the body of compiler-lowered `@lower` functions.
- `...` inside list/map literals and destructuring patterns for spread/rest bindings.

## Operators

Arithmetic:

```text
+  -  *  /  %
```

Comparison:

```text
==  !=  <  <=  >  >=  in  :
```

Logic:

```text
&&  ||  !  and  or  not
```

Null coalescing, type checks, casts, and pipelines:

```text
??  is  as  |>
```

Conditional and probabilistic:

```text
condition ? thenValue : elseValue
probability ?> expression
```

Assignment:

```text
=  +=  -=  *=  /=  %=
```

Range:

```text
..  ...  ::
```

Member, index, and call:

```axiom
value.field
value[index]
name(arg1, arg2)
name(keyword: value)
```

## Blocks and Statements

Blocks use braces.

```axiom
if (ready) {
    IO.Out.printLn("ready")
}
```

Statements are newline-delimited by convention. The parser does not require semicolons for normal statements.

## Declaration Forms

```axiom
module Name
use <Name>
typealias Name = Type
@decorator
fn name() { }
export name
namespace Name { }
let name: Type = value
imm name: Type = value
fn name(param: Type) -> ReturnType { }
fn alternate(param: Type): ReturnType { }
struct Name { }
interface Name { }
label retry
```

## Expression Forms

```axiom
name
42
"text"
true
null
(value + 1)
left + right
!enabled
target = value
target += value
maybe ?? fallback
enabled and not disabled
value is Number
value as Float
value |> transform
score > 5 ? "high" : "low"
call()
call(name=value)
object.field
object.field = value
object[index]
object[index] = value
[1, 2, 3]
[0, ...values, 4]
{ "name": "axiom" }
map { "name": "axiom" }
map { ...base, "name": "axiom" }
set { 1, 2, 3 }
vec [1.0, 2.0]
mat [[1.0, 0.0], [0.0, 1.0]]
[0..10]
[0...10::2]
```

The `:` operator is accepted as an `in` alias in expressions and `for` loops:

```axiom
let hasItem = item : values
for (item: values) {
    IO.Out.printLn(item)
}
```

Destructuring declarations can bind list positions, map keys, struct fields, defaults, nested patterns, and rest values:

```axiom
let [first, second, ...rest] = values
let [name = "anonymous"] = maybeName
let {name, age: years} = person
let [{x}] = points
```

## Style

The compiler accepts aliases such as `float`, but the documented standard style is:

- `Float`, `Int`, `Bool`, `String`, `Void`, and `Any` for built-in types.
- PascalCase for struct, interface, module, and namespace names.
- camelCase for functions, variables, fields, and methods.
- raw bytecode opcodes in uppercase strings: `bytecode("COS", x)`.
