# Exceptions and Errors

## Try / Catch / Finally

```axiom
try {
    throw errorNew("Kind", "message")
} catch (err) {
    IO.Out.printLn(err.message())
} finally {
    IO.Out.printLn("done")
}
```

`try` must be followed by at least `catch` or `finally`.

## Throw

```axiom
throw value
```

`throw` lowers to Axiom-IC exception handling.

## Exception Declarations

`exception` uses struct-like syntax:

```axiom
exception MyError {
    @property
    fn message(): String {
        ret "Custom message"
    }
}
```

The parser stores exceptions as struct declarations marked as exceptions.

## Error Values

Error values can be created with `errorNew(kind, message)`, which is a bytecode callable alias for Axiom-IC `ERROR_NEW`.

## Error Standard Library

`stdlib/Error.ax` exposes:

- `type(): String`
- `message(): String`
- `is(kind: String): Bool`

## Assert

The default standard library includes an `@escaping` `assert` function that throws an `AssertionError` when the condition is false.
