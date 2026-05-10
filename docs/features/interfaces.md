# Interfaces

## Syntax

```axiom
interface Named {
    fn name(): String
}
```

Interface bodies contain method signatures.

## Semantics

- Duplicate method names in an interface are semantic errors.
- Structs can declare implemented interfaces with `implements`.
- A struct implementing an interface must provide every required method name.
- Interface type references are distinct from struct type references in semantic analysis.

## Lowering

Interfaces lower to Axiom-IC interface definitions and interface method metadata.

