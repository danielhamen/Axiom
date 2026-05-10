# Axiom Zed Extension

Language support for Axiom high-level `.ax` source files in Zed.

## Features

- Associates `.ax` files with the `Axiom` language.
- Provides a Tree-sitter grammar for Axiom source syntax:
  - modules, imports, explicit exports;
  - decorators such as `@escaping` and `@method`;
  - type aliases, namespaces, functions, keyword-only parameters, defaults, structs, interfaces, fields, and methods;
  - `let` and `imm` bindings;
  - `if`, `while`, `for in`, `try`, `catch`, `finally`, `throw`, `break`, `continue`, `label`, and `goto`;
  - lists, maps, sets, vectors, matrices, ranges, calls, member access, indexing, assignments, and operators;
  - direct bytecode interop through normal call syntax such as `bytecode("COS", x)`.
- Ships Zed queries for highlighting, indentation, outline, bracket matching, text objects, and `main` runnables.
- Ships snippets for common declarations, control flow, ranges, bytecode interop, and standard IO calls.

## Install Locally

In Zed, run `zed: install dev extension` and select this directory:

```text
axiom/ext/zed
```

If Zed does not load the grammar, open `Zed.log` with `zed: open log`. This dev extension references the grammar through a local `file://` repository entry in `extension.toml`; because Zed fetches grammars with Git, the local grammar directory must have a commit and the `rev` must point at that commit.

## Maintenance

After changing `tree-sitter-axiom/grammar.js`, regenerate the parser:

```sh
cd axiom/ext/zed/tree-sitter-axiom
npx tree-sitter-cli generate
npx tree-sitter-cli parse ../../../examples/ExportedSurface.ax
npx tree-sitter-cli query ../languages/axiom/highlights.scm ../../../examples/ExportedSurface.ax
git add grammar.js package.json tree-sitter.json src
git commit -m "Update Axiom grammar"
git rev-parse HEAD
```

Then update `[grammars.axiom].rev` in `extension.toml`.

## References

- Zed language extension docs: https://zed.dev/docs/extensions/languages
- Zed extension development docs: https://zed.dev/docs/extensions/developing-extensions
- Zed snippets docs: https://zed.dev/docs/snippets
