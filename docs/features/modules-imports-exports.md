# Modules, Imports, and Exports

## Module Declaration

```axiom
module Random
```

`module` must appear before functions, structs, variables, and executable statements. Only one module declaration is allowed per file.

## Imports

```axiom
use <Random>
use <IO>
```

`use <Module>` imports a module by name. `include <Module>` and `import <Module>` are not valid Axiom syntax and produce targeted parser errors.

The CLI includes the standard library import paths by default unless `--no-stdlib` is passed.

## Exports

Exports are explicit declarations:

```axiom
fn random(): Float {
    ret bytecode("RAND_RANDOM")
}

export random
```

`export` is only valid at the top level. Exporting an unknown symbol is a semantic error. Duplicate exports are semantic errors.

Exportable declarations include:

- functions
- structs
- interfaces
- namespaces
- variables
- type aliases

## Module Calls

Imported modules expose their exported symbols. If a module-qualified call targets a symbol that is not exported, the compiler reports that the module does not export the callable.

