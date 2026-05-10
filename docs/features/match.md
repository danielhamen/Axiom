# Match

## Syntax

```axiom
match (status) {
    case 400:
    case 200:
        ret "ok"
    case 401..500:
        ret "client/server range"
    default:
        ret "unknown"
}
```

## Cases

Cases may be stacked. Stacked cases share the following statement block.

Range patterns are supported:

- `a..b` means `a <= value < b`
- `a...b` means `a <= value <= b`

## Default

`default:` supplies fallback statements.

## Lowering

The parser lowers `match` into an internal block:

- creates an immutable temporary binding for the match value
- emits chained `if` statements for cases
- emits the default block as the final else branch

