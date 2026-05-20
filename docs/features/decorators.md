# Decorators

Decorators use `@name` before declarations.

## Known Decorators

- `@escaping`
- `@method`
- `@staticmethod`
- `@property`
- `@inline`
- `@noinline`
- `@deprecated`

Unknown decorators are semantic errors. Duplicate decorators on the same declaration are semantic errors.

## Function Decorators

`@escaping` is valid on non-method functions. It enables call syntax without parentheses.

```axiom
@escaping
fn assertThat(condition: Bool, msg: String?) {
    if (!condition) {
        IO.Out.printLn(msg)
    }
}

assertThat 1 == 5, "bad"
```

`@inline`, `@noinline`, and `@deprecated` are accepted on functions by the semantic analyzer. They are metadata-level decorators in the current compiler.

## Struct Method Decorators

Instance methods inside structs must use `@method` or `@property`.

```axiom
struct User {
    let name: String

    @method
    fn displayName(): String {
        ret self.name
    }
}
```

Static methods use `@staticmethod`, not `@method static fn`.

```axiom
struct Id {
    @staticmethod
    fn next(): Int {
        ret 1
    }
}
```

Property methods use `@property`, cannot take parameters, and must declare a return type.
