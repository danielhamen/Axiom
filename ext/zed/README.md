# Axiom Zed Extension

Language support for Axiom high-level `.ax` source files in Zed.

## Features

- Associates `.ax` files with the `Axiom` language.
- Launches an Axiom language server from `server/axiom_lsp.py` through the Rust Zed extension adapter.
- Provides a Tree-sitter grammar for Axiom source syntax:
  - modules, imports, explicit exports;
  - decorators such as `@escaping` and `@method`;
  - type aliases, namespaces, functions, keyword-only parameters, defaults, structs, interfaces, fields, and methods;
  - `let` and `imm` bindings;
  - `if`, `elif`, `else`, `while`, `do while`, loop `else`, `for in`, `guard`, `match`, `try`, `catch`, `finally`, `throw`, `break`, `continue`, `label`, and `goto`;
  - lists, maps, sets, vectors, matrices, comprehensions, ranges, spreads, destructuring, calls, inline functions, member access, indexing, assignments, conditionals, null coalescing, type checks, casts, pipelines, and operators;
  - direct bytecode interop through normal call syntax such as `bytecode("COS", x)`.
- Ships Zed queries for highlighting, indentation, outline, bracket matching, text objects, and `main` runnables.
- Ships snippets/templates for line comments, block comments, doc comments, documented modules/functions/methods/structs/interfaces/namespaces, exceptions, control flow, destructuring, spread literals, conditional expressions, pipelines, casts, type checks, ranges, bytecode interop, and standard IO calls.
- Provides LSP features:
  - completion for keywords, snippets, built-in types, workspace symbols, modules, and standard-library members;
  - method completions after `value.` using lightweight local type inference;
  - hover documentation from Axiom docstrings;
  - go-to-definition for workspace and standard-library symbols, including compiler-level types such as `Number`;
  - find references and rename edits across `.ax` files;
  - quick fixes for missing standard-library imports, unknown module names, and mistyped decorators;
  - formatting for common Axiom indentation and documentation-comment layout;
  - inlay hints for simple inferred local binding types;
  - document and workspace symbols;
  - signature help for indexed functions;
  - document links for `use <Module>` and `@see Symbol`;
  - lightweight diagnostics for unmatched delimiters, duplicate declarations, unresolved imports, unknown decorators, and missing explicit extension imports.

## Install Locally

Requirements:

- Rust with the Zed extension target installed:

```sh
rustup target add wasm32-wasip1
```

- `python3` available in the environment Zed uses to launch language servers.

In Zed, run `zed: install dev extension` and select this directory:

```text
axiom/ext/zed
```

If Rust was installed after Zed was already running, fully quit and reopen Zed before installing the dev extension. If macOS-launched Zed cannot find `rustc`, launch Zed from a shell once so it inherits the Rust path.

If Zed does not load the grammar or server, open `Zed.log` with `zed: open log`. This dev extension references the grammar through a local `file://` repository entry in `extension.toml`; because Zed fetches grammars with Git, the local grammar directory must have a commit and the `rev` must point at that commit.

## Verification

From this directory:

```sh
cargo check --target wasm32-wasip1
python3 -m py_compile server/axiom_lsp.py
python3 -m json.tool snippets/axiom.json >/dev/null
npx tree-sitter-cli query languages/axiom/highlights.scm ../../stdlib/Char.ax --grammar-path grammars/axiom --quiet
```

## Maintenance

After changing `tree-sitter-axiom/grammar.js`, regenerate the parser:

```sh
cd axiom/ext/zed/tree-sitter-axiom
npx tree-sitter-cli generate
npx tree-sitter-cli test
npx tree-sitter-cli parse ../../../examples/ExportedSurface.ax
npx tree-sitter-cli query ../languages/axiom/highlights.scm ../../../examples/ExportedSurface.ax
git add grammar.js package.json tree-sitter.json src test
git commit -m "Update Axiom grammar"
git rev-parse HEAD
```

Then update `[grammars.axiom].rev` in `extension.toml`.

The extension manifest follows Zed's current language-extension layout:

- `extension.toml` provides the extension metadata and grammar registration.
- `src/lib.rs` is the Rust extension adapter that launches the Python language server.
- `server/axiom_lsp.py` implements the Axiom language server.
- `standard-library/*.ax` provides source targets for compiler-level built-in types that do not otherwise have `.ax` source files.
- `languages/axiom/config.toml` associates `.ax` files with the `Axiom` language and configures comments, brackets, and editor defaults.
- `languages/axiom/*.scm` provide Tree-sitter-powered highlighting, indentation, outline items, bracket matching, text objects, and runnables.
- `snippets/axiom.json` provides language snippets.

Zed dev extensions can be installed locally without publishing. For publishing, Zed expects the extension directory to contain an accepted license file and a grammar repository/revision that it can fetch.

## References

- Zed language extension docs: https://zed.dev/docs/extensions/languages
- Zed extension development docs: https://zed.dev/docs/extensions/developing-extensions
- Zed snippets docs: https://zed.dev/docs/snippets
