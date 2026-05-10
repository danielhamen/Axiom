# Errors and Exceptions

Axiom exposes Axiom-IC exception bytecode through high-level `try`, `catch`, `finally`, and `throw` syntax plus bytecode helper aliases.

## Throwing

```axiom
throw errorNew("IO", "failed to read file")
```

`throw` lowers to the Axiom-IC `THROW` instruction. Error values can be created with `errorNew`, which maps to `ERROR_NEW`.

## Try/Catch/Finally

```axiom
try {
    throw errorNew("Example", "boom")
} catch (err) {
    IO.Out.printLn(errorType(err))
    IO.Out.printLn(errorMessage(err))
} finally {
    IO.Out.printLn("done")
}
```

The compiler lowers exception blocks to:

- `TRY`
- `CATCH`
- `FINALLY`
- `END_TRY`
- `THROW`

`catch (err)` introduces a local symbol for the caught error value.

## Error Helpers

Axiom-IC error operations are available through bytecode callable aliases:

```axiom
let err = errorNew("Type", "message")
let kind = errorType(err)
let message = errorMessage(err)
let matches = errorIs(err, "Type")
let current = errGet()
errClear()
```

Representative mapping:

- `errorNew(...)` -> `ERROR_NEW`
- `errorType(error)` -> `ERROR_TYPE`
- `errorMessage(error)` -> `ERROR_MESSAGE`
- `errorIs(error, type)` -> `ERROR_IS`
- `errGet()` -> `ERR_GET`
- `errClear()` -> `ERR_CLEAR`

## Types

Use `Error` for error values.

```axiom
fn fail() -> Error {
    ret errorNew("Example", "failed")
}
```

`Exception` is accepted as an alias for `Error`.

## Finally Behavior

`finally` runs after the protected block and catch block according to Axiom-IC exception semantics. Use it for cleanup-style code such as writing logs or resetting state.

```axiom
try {
    IO.Out.printLn("work")
} finally {
    IO.Out.printLn("cleanup")
}
```

## Low-Level Interop

All exception operations can be called through `bytecode(...)` or `bytecodeVoid(...)` when a standard helper is not enough.

```axiom
let err = bytecode("ERROR_NEW", "Config", "missing")
bytecodeVoid("THROW", err)
```
