# Function Arguments

## Positional Arguments

```axiom
fn add(a: Int, b: Int): Int {
    ret a + b
}

add(1, 2)
```

Parameters are positional by default.

## Default Arguments

```axiom
fn roundTo(x: Number, places: Int = 0): Number {
    ret x
}

roundTo(3.14)
roundTo(3.14, 2)
```

Default values are checked semantically against the parameter type.

## Keyword-Only Arguments

Use `*` in the parameter list to mark following parameters keyword-only:

```axiom
fn resize(width: Int, *, height: Int, scale: Number = 1): Int {
    ret width * height
}

resize(10, height=20)
resize(10, height=20, scale=2)
```

Keyword arguments use `=`.

```axiom
resize(10, height: 20) // parse error: use =
```

## Validation

The semantic analyzer reports:

- too many positional arguments
- duplicate keyword arguments
- unknown keyword arguments
- argument type mismatches
- missing required keyword-only arguments through overload matching

