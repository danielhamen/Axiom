# Axiom v1 Master Plan

This plan is the stabilization track for making Axiom suitable for version 1.
The goal is not to add syntax for its own sake. The goal is a strict,
predictable, performant language that can build serious CLI tools, services,
data tools, UI engines, simulations, and games.

## v1 Release Goals

- Correctness first: parsing, verification, semantic analysis, bytecode
  emission, runtime verification, and editor intelligence must agree.
- Strict by default: unknown symbols, ambiguous overloads, invalid generics,
  bad control flow, unsafe mutation, bad exports, and unreachable code should be
  surfaced with actionable diagnostics.
- Stable core: every v1 feature must have syntax docs, stdlib docs, runtime
  tests, compiler tests, and Zed LSP coverage.
- Performance target: reach a practical 5x improvement on representative
  workloads through bytecode optimization, specialized stdlib lowering, faster
  dispatch, and profiling-guided runtime changes.
- Capable stdlib: include enough built-in modules to write real applications
  without shelling out for common tasks.
- Tooling parity: completions, hover docs, go-to-definition, snippets,
  diagnostics, formatting, symbol search, and module indexing should feel
  reliable in Zed.

## Current Strengths

- Modules, source imports, exports, namespaces, structs, inheritance,
  interfaces, visibility, and constructors.
- First pass union type syntax, generic collection type refs, tuple refs, and
  primitive extension methods.
- Docstrings, metadata emission, decorators, lowerable stdlib wrappers, and
  operator methods.
- Match lowering, loops, try/catch/finally, defer, entry points, goto/labels,
  comprehensions, and native char support.
- Axiom-IC bytecode runtime with arithmetic, strings, regex, SQL, JSON, files,
  OS/path ops, collections, vectors, matrices, structs, interfaces, errors, and
  optimizer scaffolding.
- Zed extension with tree-sitter grammar, snippets, language server, module
  completions, doc hovers, and member completions.

## Blocking Gaps

- Enums and tagged unions are not first-class runtime/type-system constructs.
- Generics do not yet support declared type parameters, constraints, variance,
  specialization, or inference across user-defined functions.
- Pattern matching is useful but not yet exhaustive, destructuring-first, or
  variant-aware.
- Async, tasks, promises/futures, event loops, channels, timers, and async I/O
  are missing.
- Package management, versioned modules, lockfiles, and module visibility rules
  are not v1-grade.
- Diagnostics need more fix suggestions, expected/received type shapes,
  near-miss name suggestions, import suggestions, and stable diagnostic codes
  across semantic errors.
- Runtime performance still depends heavily on generic Value dispatch and
  repeated dynamic checks.
- Game/UI workloads need native primitives for time, input, windows, graphics
  bindings, assets, math, audio, and hot reload.

## Language Features

### Type System

- Add full enum declarations:
  - C-style enums: `enum Color { Red, Green, Blue }`
  - tagged unions: `enum Result<T, E> { Ok(T), Err(E) }`
  - payload structs: `Some(value: T)`, `Event.MouseMove(x: Float, y: Float)`
  - exhaustive matching and variant constructors.
- Add generic declarations:
  - `fn id<T>(value: T) -> T`
  - `struct Box<T> { value: T }`
  - `interface Drawable<TContext> { fn draw(self: Self, ctx: TContext) }`
  - constraints: `T: Interface`, `T: Number`, `T: Copy`, `T: Error`
  - defaults: `Map<K = String, V = Any>`
  - type aliases with parameters.
- Strengthen inference:
  - infer homogeneous list/set/map element types;
  - infer union element types for heterogeneous collections;
  - infer function expression parameter and return types from expected context;
  - infer method return types using receiver generics;
  - propagate generic methods like `List<T>.map<U>() -> List<U>`.
- Add type narrowing:
  - `if value is String { ... }`
  - null checks narrow optionals;
  - match arms narrow enum variants;
  - error catches narrow error types.
- Add stricter mutability:
  - immutable binding cannot mutate mutable collections unless explicitly marked;
  - readonly views for lists/maps/sets;
  - copy/clone semantics documented and checked.

### Pattern Matching And Destructuring

- Add destructuring declarations:
  - `let [x, y] = pair`
  - `let {name, age} = user`
  - `for ([key, value] in map.entries())`
- Add match patterns:
  - literals, ranges, guards, wildcard, binding, list, map, struct, enum variant;
  - exhaustiveness checks for enums and booleans;
  - unreachable arm diagnostics.
- Add `if let` and `while let` for option/result-style workflows.

### Functions And Control Flow

- Add async/await:
  - `async fn fetch(...) -> Response`
  - `let data = await request`
  - task groups, cancellation, timeout, and structured concurrency.
- Add generators/iterators:
  - `yield`, lazy pipelines, custom iterator protocols.
- Add explicit effects where useful:
  - `throws`, `async`, `unsafe`, and maybe `io` markers for strict builds.
- Add compile-time functions/macros only after the core is stable.

### Modules And Packages

- Add a package manifest:
  - name, version, dependencies, build target, native libs, entry points.
- Add versioned imports:
  - `use <pkg:module>`
  - local aliases: `use <HTTP> as http`
- Add visibility and public API checks:
  - exported APIs cannot expose private/unexported types.
- Add package lockfile and reproducible builds.

## Standard Library Roadmap

### Already Started

- `IO`, `JSON`, `OS`, `Path`, `Math`, `Random`, collections, strings, errors,
  vectors, matrices, primitive types.

### Needed For v1

- `Time`: monotonic time, wall time, sleep, timers, durations.
- `Process`: args, env, exit, spawn, pipes, status.
- `HTTP`: client fetch, headers, body, status, JSON helpers, timeouts.
- `Server`: HTTP server, routing, request/response, websocket foundation.
- `Net`: TCP/UDP sockets, address parsing, DNS.
- `Async`: task spawn, await, channels, timers, cancellation.
- `Crypto`: hash, HMAC, random bytes, UUID.
- `Encoding`: UTF-8, base64, hex, URL encoding.
- `Compression`: gzip/deflate/zstd where available.
- `FS`: higher-level filesystem traversal, copy/move, temp dirs, watchers.
- `Log`: levels, structured fields, sinks, formatting.
- `Test`: assertions, fixtures, parameterized tests, expected errors.
- `Bench`: microbench harness, warmups, stats, regression thresholds.
- `Reflect`: type/member metadata, docstrings, annotations.
- `FFI`: native library loading and C ABI calls, gated behind `unsafe`.
- `UI`: retained/immediate UI abstractions after runtime event loop exists.
- `Game`: clock, input, asset loading, scene loop, math integration, audio hooks.

## Diagnostics Plan

- Give every compiler diagnostic a stable code and category.
- Always include expected type, received type, and source span when known.
- Add did-you-mean suggestions for identifiers, modules, fields, methods,
  decorators, doc tags, bytecode opcodes, and enum variants.
- Add import suggestions: `Unknown identifier: Random` should suggest
  `use <Random>` when the module exists.
- Add fix suggestions:
  - replace misspelled symbol;
  - add missing import;
  - add missing return;
  - convert `=` to `==` in conditions when detectable;
  - add type annotation for ambiguous empty collection.
- Add strictness levels:
  - default v1 strict;
  - pedantic for CI;
  - compatibility mode only for migration.

## Runtime And Performance Plan

The 5x target requires several layers. No single pass will deliver it.

### Optimizer Passes

- Constant fold arithmetic, comparisons, boolean logic, string/path operations,
  math intrinsics, and type checks where operands are static.
- Simplify constant conditional jumps and remove newly unreachable blocks.
- Peephole passes:
  - remove self-loads;
  - collapse repeated fills;
  - collapse load ranges;
  - remove redundant type hints/assertions after compiler proof;
  - fold `CALL` to direct function index where overload resolution is static.
- Data-flow passes:
  - copy propagation;
  - constant propagation;
  - dead store elimination;
  - liveness-based slot reuse;
  - escape analysis for struct/list temporaries.
- Inline passes:
  - inline `@lower` wrappers;
  - inline tiny pure functions;
  - specialize generic functions after monomorphization.

### Runtime Architecture

- Replace hot `Value` dynamic checks with typed fast paths for numbers, strings,
  lists, vectors, and matrices.
- Add opcode profiling counters and flame-friendly traces.
- Use resolved operand indexes and function indexes everywhere possible.
- Add packed numeric vectors/matrices and avoid boxing in tight loops.
- Add string interning for identifiers, enum variants, field names, and modules.
- Cache method lookup and struct field indexes.
- Add benchmark suites:
  - numeric loops;
  - list/map pipelines;
  - JSON parse/dump;
  - matrix operations;
  - function-call heavy code;
  - game-loop style update/render simulation.

## Editor And Tooling Plan

- Zed language server:
  - full workspace symbol index;
  - import-aware completions;
  - module member completions;
  - generic-aware method completions;
  - enum variant completions;
  - hover docstrings;
  - go-to-definition for source, stdlib, generated enum constructors, and types;
  - code actions for missing imports and did-you-mean replacements.
- Formatter:
  - stable formatting for declarations, docstrings, match arms, generics,
    chained calls, and collections.
- Test runner:
  - source tests;
  - bytecode runtime tests;
  - expected diagnostic tests;
  - Zed LSP protocol tests.

## Execution Phases

### Phase 0: Stabilize What Exists

- Freeze the current syntax surface in docs.
- Add regression tests around every existing feature.
- Strengthen verifier and semantic diagnostics.
- Add missing utility modules with existing bytecode ops.
- Expand optimizer peepholes and constant folding.

### Phase 1: Core Type-System Completion

- Full enum/tagged-union AST, semantic model, runtime representation, and match
  exhaustiveness.
- Declared generics with constraints for functions, structs, interfaces, and
  type aliases.
- Generic-aware stdlib method signatures.
- Type narrowing and destructuring checks.

### Phase 2: Runtime Performance

- Profiling hooks and benchmark suite.
- Data-flow optimizer.
- Direct dispatch and fast typed paths.
- Slot liveness and allocation improvements.
- Function inlining and monomorphization.

### Phase 3: Async And Systems Stdlib

- Event loop and task runtime.
- `async`/`await`, timers, cancellation, channels.
- HTTP client/server, sockets, process spawning, filesystem watchers.

### Phase 4: Application And Game Readiness

- UI/game module foundations.
- Asset pipeline.
- Hot reload hooks.
- Native interop story.
- Packaging, docs, examples, and templates.

## v1 Acceptance Checklist

- All source docs match the implementation.
- Every public stdlib function has a docstring and LSP hover.
- Every language feature has positive and negative tests.
- Every diagnostic has a code, source span, and actionable text.
- Runtime verifier rejects malformed bytecode before execution.
- Optimizer output is tested and benchmarked.
- Zed extension compiles, loads, assigns `.ax`, and provides stable completions.
- No known crashes on invalid input.
- Benchmarks show targeted multi-pass speedups with recorded baselines.
