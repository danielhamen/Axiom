# Labels and Goto

## Syntax

```axiom
label start
goto start
```

Labels and gotos are statement-level control-flow features.

## Lowering

`label name` emits a bytecode label. `goto name` emits an unconditional jump.

## Notes

The compiler does not currently document structured verification for all label/goto misuse beyond parse-time statement recognition and bytecode emission.

