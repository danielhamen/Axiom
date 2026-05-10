# Decorators and Exports

Decorators attach compile-time behavior to declarations.

```axiom
@escaping
fn pass() -> String {
    ret "called"
}

IO.Out.printLn(pass)
IO.Out.printLn(pass())
```

Decorators use `@name` before a declaration. Decorator arguments are reserved for future use and are parsed but not interpreted yet.

## `@escaping`

`@escaping` is valid on non-method functions. It allows a bare identifier expression to call the function with no arguments.

```axiom
@escaping
fn timestamp() -> Any {
    ret IO.timeNow()
}

let value = timestamp
```

Rules:

- The function must be callable with no arguments.
- Required parameters are not allowed on an escaping function.
- Defaulted parameters are allowed.
- Struct methods cannot be `@escaping`.
- Non-escaping functions must still be called with `()`.

## `@method` and `@staticmethod`

Every instance method inside a `struct` body must be annotated with `@method`.
Every static method inside a `struct` body must be annotated with `@staticmethod`.

```axiom
struct Point {
    x: Int
    y: Int

    @method
    fn move(dx: Int, dy: Int) -> Point {
        self.x += dx
        self.y += dy
        ret self
    }

    @staticmethod
    fn origin() -> Point {
        ret Point(0, 0)
    }
}
```

This makes method intent explicit and prevents accidentally declaring the wrong method kind.

## `@property`

`@property` marks a non-static struct method as property-like. It must declare a return type and cannot take parameters.

```axiom
struct User {
    rawName: String

    @property
    fn name() -> String {
        ret rawName
    }
}

let user = User("Daniel")
IO.Out.printLn(user.name)
```

## Exports

Source module imports only expose declarations listed by explicit `export` declarations. `export` is a top-level declaration, not a decorator or a prefix on another declaration.

```axiom
module Greeter

fn greeting(name: String) -> String {
    ret "Hello, " + name
}

fn privateHelper() -> String {
    ret "hidden"
}

export greeting
```

Importers can call `greeting`, but not `privateHelper`.

```axiom
use <Greeter>

IO.Out.printLn(greeting("Axiom"))
IO.Out.printLn(Greeter.greeting("Axiom"))
```

Exportable source declarations:

- functions;
- structs;
- interfaces;
- namespaces;
- type aliases;
- top-level variables.

Example module with a mixed exported surface:

```axiom
module ExportedSurface

typealias Label = String

interface Named {
    fn name() -> Label
}

struct Widget implements Named {
    title: Label

    @method
    fn name() -> Label {
        ret self.title
    }

    @staticmethod
    fn make(title: Label) -> Widget {
        ret Widget(title)
    }
}

namespace Tools {
    let suffix: Label = "!"

    fn upper(value: Label) -> Label {
        ret value.toUpperCase()
    }
}

imm defaultTitle: Label = "widget"

export Label
export Named
export Widget
export Tools
export defaultTitle
```

Importer:

```axiom
use <ExportedSurface>

let widget: Widget = Widget.make(defaultTitle)
IO.Out.printLn(Tools.upper(widget.name()).concat(Tools.suffix))
```

When compiling a module to Axiom-IC bytecode, exported source functions emit `.export <function>`.

`@export`, `export fn`, `export struct`, and similar prefixed declaration forms are not valid export syntax. Write the declaration first, then export its name:

```axiom
fn sum() -> Int {
    ret 0
}

export sum
```

## Other Accepted Decorators

These decorators are accepted as metadata today and reserved for future compiler behavior:

- `@inline`: marks a function as a future inline candidate.
- `@noinline`: marks a function as a future no-inline candidate.
- `@deprecated`: marks a declaration as deprecated metadata.

Unknown decorators produce a semantic error so misspellings do not silently change behavior.
