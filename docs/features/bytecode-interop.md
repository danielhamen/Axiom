# Bytecode Interop

## Intrinsics

Axiom exposes two compiler-recognized functions:

```axiom
bytecode("OPCODE", operands...)
bytecodeVoid("OPCODE", operands...)
```

`bytecode` returns a value when the target opcode has an implicit result operand. `bytecodeVoid` emits the opcode using only the explicit operands supplied by the call.

## Opcode Validation

The semantic analyzer checks:

- an opcode argument is present
- the opcode argument is a string literal
- the opcode is known
- operand count matches the opcode arity
- mutating opcodes are not passed immutable bindings for mutating operands

Example:

```axiom
fn bad(self: Matrix) {
    bytecodeVoid("MAT_SET", self, 0, 1) // semantic error
}
```

## NOP

`bytecode("NOP")` is accepted as a pseudo-op and emits no bytecode operation. `NOP` does not accept operands.

## Standard Library Use

The standard library uses bytecode intrinsics to expose Axiom-IC operations as high-level Axiom functions and methods.

