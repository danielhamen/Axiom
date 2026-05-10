# Structs

## Syntax

```axiom
struct User {
    let name: String
    imm id: Int

    @property
    fn label(): String {
        ret self.name
    }

    @method
    fn greet(): String {
        ret "Hello " + self.name
    }

    @staticmethod
    fn kind(): String {
        ret "User"
    }
}
```

## Fields

Fields can use `let` or `imm`. Field visibility modifiers are accepted:

```axiom
public let x: Int
private let secret: String
protected imm id: Int
```

Immutable fields cannot be assigned after construction.

## Methods

Instance methods inside a struct must be decorated with `@method` or `@property`.

Static methods use `@staticmethod`.

`@property` methods:

- cannot take parameters
- must declare a return type
- are accessed as properties

## Construction

Struct constructors accept positional values for fields in declaration order:

```axiom
let user = User("Daniel", 1)
```

Keyword constructor arguments are currently rejected.

## Inheritance and Interfaces

The parser supports:

```axiom
struct Child extends Parent implements Named {
}
```

Semantic checks require `extends` targets to be structs and `implements` targets to be interfaces.

## Lowering

Structs lower to Axiom-IC struct definitions, fields, visibility metadata, immutable field metadata, method bindings, static method bindings, and constructors.

