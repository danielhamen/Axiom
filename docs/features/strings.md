# Strings

## Literals

```axiom
let greeting = "Hello"
```

Supported escape sequences in string literals:

- `\n`
- `\r`
- `\t`
- `\"`
- `\\`

Other escaped characters are accepted as the escaped character.

## Methods

String extension methods are provided by `stdlib/String.ax`:

- `length(): Int`
- `toUpperCase(): String`
- `toLowerCase(): String`
- `trim(): String`
- `find(needle: String): Int`
- `substring(start: Int): String`
- `split(separator: String): List<String>`
- `concat(other: String): String`
- `equals(other: String): Bool`
- `toString(): String`

Example:

```axiom
let x = "Hello"
IO.Out.printLn(x.toUpperCase())
```

## Concatenation

The `+` operator lowers to string concatenation if either operand is statically known as `String`.
