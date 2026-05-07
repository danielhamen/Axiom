# Standard Library

The current standard library is compiler-backed. Names in the `IO` facade lower directly to Axiom-IC bytecode instructions and are available by default.

`stdlib/IO.ax` exists so `use <IO>` resolves like a normal source module, but the actual functions are recognized by the semantic analyzer and bytecode emitter.

## IO.Out

```axiom
IO.Out.print(value: Any) -> Void
IO.Out.printLn(value: Any) -> Void
IO.Out.println(value: Any) -> Void
```

Bytecode:

- `PRINT`
- `PRINTLN`

## IO.In

```axiom
IO.In.readFile(path: String) -> String
IO.In.fileExists(path: String) -> Boolean
IO.In.readJson(path: String) -> Any
IO.In.parseJson(text: String) -> Any
```

Bytecode:

- `READ_FILE`
- `FILE_EXISTS`
- `JSON_FILE_LOAD`
- `JSON_STR_LOAD`

Interactive stdin is not exposed yet because the current Axiom-IC bytecode surface does not define a stdin read instruction.

## IO.Out Files and JSON

```axiom
IO.Out.writeFile(path: String, value: Any) -> Void
IO.Out.appendFile(path: String, value: Any) -> Void
IO.Out.deleteFile(path: String) -> Void
IO.Out.writeJson(path: String, value: Any) -> Void
IO.Out.toJson(value: Any) -> String
```

Bytecode:

- `WRITE_FILE`
- `APPEND_FILE`
- `DELETE_FILE`
- `JSON_FILE_DUMP`
- `JSON_STR_DUMP`

## Time

```axiom
IO.timeNow() -> Any
IO.sleep(milliseconds: Int) -> Void
```

Bytecode:

- `TIME_NOW`
- `SLEEP`

## Example

```axiom
IO.Out.print("Axiom ")
IO.Out.printLn("IO")

let exists: Bool = IO.In.fileExists("main.ax")
IO.Out.printLn(exists)
```

