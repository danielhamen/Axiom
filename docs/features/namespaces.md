# Namespaces

## Syntax

```axiom
namespace Math {
    fn square(x: Number): Number {
        ret x * x
    }

    namespace Constants {
        let pi: Number = 3.14159
    }
}
```

Namespaces may contain:

- functions
- variables
- nested namespaces

Other declaration kinds inside a namespace are semantic errors.

## Calls and Access

```axiom
Math.square(4)
Math.Constants.pi
```

Namespace functions lower to Axiom-IC namespace bindings and `NAMESPACE_CALL`. Namespace variables lower to namespace storage and `NAMESPACE_GET`.

## Exports

Namespaces can be exported from modules:

```axiom
namespace Tools {
    fn id(x: Any): Any {
        ret x
    }
}

export Tools
```

