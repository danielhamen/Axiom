# Type Aliases

## Syntax

```axiom
typealias Id = Int
typealias Name = String
typealias Scores = List<Number>
```

`typealias` is only valid at the top level.

## Semantics

- Duplicate aliases are semantic errors.
- Recursive aliases are semantic errors.
- Alias targets are resolved through the same type resolver as annotations.
- Aliases may be exported.

## Lowering

Type aliases emit Axiom-IC `TYPE_ALIAS` metadata in the entry function.

## Limits

Aliases are compile-time type names. They do not create a new runtime wrapper type.

