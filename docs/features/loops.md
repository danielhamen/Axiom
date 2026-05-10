# Loops

## For-In

```axiom
for (item in iterable) {
    IO.Out.printLn(item)
}
```

The current emitter materializes the iterable as a list-like value and iterates by index.

## While

```axiom
while (condition) {
    // body
}
```

## Do While

```axiom
do {
    // body
} while (condition)
```

## Break and Continue

```axiom
break
continue
```

`break` and `continue` are only valid inside loops.

## Loop Else

`for`, `while`, and `do while` support `else` blocks:

```axiom
while (condition) {
    if (done) {
        break
    }
} else {
    IO.Out.printLn("completed without break")
}
```

The `else` block runs when the loop completes without `break`.

