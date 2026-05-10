# Structs, Interfaces, and Namespaces

Axiom structs, interfaces, and namespaces map closely to the Axiom-IC structure, interface, and namespace bytecode operations.

## Structs

```axiom
struct Point {
    x: Float
    y: Float
}

let point = Point(1.0, 2.0)
IO.Out.printLn(point.x)
point.y = 4.0
```

Struct declarations lower to Axiom-IC struct definition operations such as:

- `STRUCT_DEF_NEW`
- `STRUCT_DEF_NAME`
- `STRUCT_DEF_FIELD`
- `STRUCT_DEF_FIELD_DEFAULT`
- `STRUCT_DEF_FIELD_IMMUTABLE`
- `STRUCT_DEF_FIELD_VISIBILITY`
- `STRUCT_DEF_METHOD`
- `STRUCT_DEF_STATIC_METHOD`
- `STRUCT_DEF_EXTEND`
- `STRUCT_DEF_IMPLEMENT`
- `STRUCT_DEF_SEAL`

Instances lower through `STRUCT_NEW` and `STRUCT_INIT`.

## Fields

Fields can declare a type and optional default value.

```axiom
struct User {
    name: String
    active: Bool = true
}

let user = User("Daniel")
```

Fields are initialized by constructor position. Defaults are used by the runtime when the bytecode struct definition includes them.

## Immutable Fields

Use `imm` before a field declaration to mark the field immutable.

```axiom
struct User {
    imm id: Int
    name: String
}
```

Immutable fields lower to `STRUCT_DEF_FIELD_IMMUTABLE`. Mutating an immutable field is rejected by the runtime.

## Visibility

Fields and methods can be marked `public`, `private`, or `protected`.

```axiom
struct Account {
    public name: String
    private balance: Float = 0.0

    public fn label() -> String {
        ret self.name
    }
}
```

Visibility metadata lowers to Axiom-IC struct field and method definition metadata. Current source-level semantic checks focus on declaration shape; runtime visibility enforcement follows Axiom-IC behavior.

## Instance Methods and `self`

```axiom
struct Point {
    x: Float
    y: Float

    @method
    fn move(dx: Float, dy: Float) -> Point {
        self.x += dx
        self.y += dy
        ret self
    }
}

let point = Point(1.0, 2.0)
point = point.move(3.0, 4.0)
```

Instance methods receive `self` from the Axiom-IC `SELF` operation and lower to `STRUCT_CALL`.

Because method calls cross a function frame, return `self` and assign the result when the caller needs the updated value to be visible.

## Static Methods

```axiom
struct Point {
    x: Float
    y: Float

    @method
    static fn origin() -> Point {
        ret Point(0.0, 0.0)
    }
}

let origin = Point.origin()
```

Static methods lower to `STRUCT_DEF_STATIC_METHOD` and calls lower to `STRUCT_STATIC_CALL`. Static methods do not receive `self`.

## Extending Structs

```axiom
struct Entity {
    id: Int
}

struct User extends Entity {
    name: String
}
```

`extends` lowers to `STRUCT_DEF_EXTEND`.

## Interfaces

Interfaces declare required method signatures.

```axiom
interface Drawable {
    fn draw() -> Void
}

struct Button implements Drawable {
    label: String

    fn draw() -> Void {
        IO.Out.printLn(self.label)
    }
}
```

Interface declarations lower to Axiom-IC interface metadata:

- `INTERFACE_NEW`
- `INTERFACE_NAME`
- `INTERFACE_METHOD`

Struct implementations lower to `STRUCT_DEF_IMPLEMENT`. Runtime checks can use operations such as `STRUCT_IMPLEMENTS`, `STRUCT_INTERFACES`, and `INTERFACE_HAS` through bytecode helper aliases.

## Struct Reflection Helpers

Axiom-IC struct reflection operations are available through bytecode aliases:

```axiom
let typeName = structTypeof(point)
let fields = structFields(point)
let methods = structMethods(point)
let isPoint = structIs(point, "Point")
```

Use [Bytecode Interop](bytecode-interop.md) for low-level struct operations not covered by high-level syntax.

## Namespaces

Namespaces group values and functions under qualified names.

```axiom
namespace Geometry {
    let label: String = "geometry"

    fn unit() -> Point {
        ret Point(1.0, 1.0)
    }

    namespace Format {
        fn pointName() -> String {
            ret "Point"
        }
    }
}

IO.Out.printLn(Geometry.label)
let point = Geometry.unit()
IO.Out.printLn(Geometry.Format.pointName())
```

Namespaces lower to:

- `NAMESPACE_NEW`
- `NAMESPACE_ADD`
- `NAMESPACE_BIND_FN`
- `NAMESPACE_GET`
- `NAMESPACE_CALL`

Nested namespaces use dot-separated member paths.

## Source Module Qualification

Imported source modules can be called through their module name.

```axiom
use <Random>

let value = Random.random()
```

This is a compile-time resolution feature for source modules. It is separate from runtime `namespace` declarations.
