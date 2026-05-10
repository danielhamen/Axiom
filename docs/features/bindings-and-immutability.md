# Bindings and Immutability

## Syntax

```axiom
let name = value
let name: Type = value

imm name = value
imm name: Type = value
```

`let` declares a mutable local binding. `imm` declares an immutable local binding.

Statement terminators can be newlines or semicolons.

## Semantics

- A declared type is optional.
- If a type annotation is present, the initializer must be assignable to that type.
- If no type annotation is present, the compiler infers the type from the initializer.
- Assigning to an immutable binding is a semantic error.
- Function parameters are immutable inside the function body.
- Instance `self` for struct methods is immutable.

## Mutating Data APIs

Mutating extension methods on data structures must be called on a mutable local binding:

```axiom
let values = [1, 2]
values.push(3)

imm fixed = [1, 2]
fixed.push(3) // semantic error
```

The compiler lowers supported mutating methods directly against the receiver slot so bytecode immutable-slot failures are caught before execution.

Covered mutating methods:

- `List.push`, `List.pop`, `List.fill`, `List.insert`, `List.erase`, `List.clear`, `List.reverse`, `List.sort`, `List.set`
- `Map.set`, `Map.delete`
- `Set.add`, `Set.delete`
- `Vector.push`, `Vector.set`
- `Matrix.set`

