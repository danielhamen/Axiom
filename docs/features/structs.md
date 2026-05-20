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

Custom constructors use `@constructor` on an `init` instance method.

`@property` methods:

- cannot take parameters
- must declare a return type
- are accessed as properties

## Construction

Without a custom constructor, struct constructors accept positional values for fields in declaration order:

```axiom
let user = User("Daniel", 1)
```

To define a custom constructor:

```axiom
struct User {
    name: String = ""
    id: Int = 0

    @constructor
    fn init(name: String, id: Int) {
        self.name = name
        self.id = id
    }
}
```

Rules:

- `@constructor` is only valid on struct methods
- the method name must be `init`
- it cannot also use `@method`, `@property`, or `@staticmethod`
- it cannot declare a return type
- only one `@constructor` is allowed per struct

When a custom constructor exists, `StructName(...)` is validated against the `init` parameter list and invokes `init` on a newly created struct instance.

Without a custom constructor, fields can also be supplied by name:

```axiom
let user = User(id=1, name="Daniel")
let partial = User(id=2)
```

Named construction maps field names back onto struct field order and keeps defaults for omitted fields.

## Inheritance and Interfaces

The parser supports:

```axiom
struct Child extends Parent implements Named {
}
```

Semantic checks require `extends` targets to be structs and `implements` targets to be interfaces.

## Lowering

Structs lower to Axiom-IC struct definitions, fields, visibility metadata, immutable field metadata, method bindings, static method bindings, and constructors.
