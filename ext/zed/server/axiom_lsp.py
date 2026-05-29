#!/usr/bin/env python3
"""Small stdio LSP server for Axiom source files.

The server is intentionally dependency-free so the Zed extension can launch it
from a local checkout. It provides the semantic editor surface Zed expects:
completion, hover, definitions, references, rename edits, symbols, document
links, signature help, and lightweight diagnostics.
"""

from __future__ import annotations

import json
import os
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path
from urllib.parse import unquote, urlparse

IDENT_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
WORD_RE = re.compile(r"\b[A-Za-z_][A-Za-z0-9_]*\b")
DOC_RE = re.compile(r"/\*\*(.*?)\*/", re.DOTALL)
DECL_NAME_PATTERN = r"(?:[A-Za-z_][A-Za-z0-9_]*|==|!=|<=|>=|<|>|\+|-|\*|/|%|:)"
DECL_RE = re.compile(
    r"(?m)^(?P<indent>\s*)(?:(?P<export>export)\s+)?"
    r"(?P<kind>module|namespace|struct|exception|interface|typealias|fn)\s+"
    rf"(?P<name>{DECL_NAME_PATTERN})"
)
FUNCTION_RE = re.compile(
    rf"(?m)^(?P<indent>\s*)fn\s+(?P<name>{DECL_NAME_PATTERN})"
    r"\s*(?P<params>\([^)]*\))\s*(?P<return>(?:->|:)\s*[A-Za-z_][A-Za-z0-9_<>, |?]*)?"
)
MODULE_RE = re.compile(r"(?m)^\s*module\s+([A-Za-z_][A-Za-z0-9_]*)")
USE_RE = re.compile(r"use\s*<\s*([A-Za-z_][A-Za-z0-9_./\\-]*)\s*>")
VARIABLE_DECL_RE = re.compile(
    r"(?m)^\s*(?:let|imm)\s+"
    r"(?P<name>[A-Za-z_][A-Za-z0-9_]*)"
    r"\s*(?::\s*(?P<type>[^=\n]+))?"
    r"\s*(?:=\s*(?P<value>[^\n]+))?"
)
STRUCT_BLOCK_RE = re.compile(
    r"(?ms)^\s*struct\s+(?P<name>[A-Za-z_][A-Za-z0-9_]*)(?P<header>[^{]*)\{(?P<body>.*?)^\s*\}"
)
STRUCT_FIELD_RE = re.compile(
    r"(?m)^\s*(?:(?:public|private|protected)\s+)?(?:imm\s+)?"
    r"(?P<name>[A-Za-z_][A-Za-z0-9_]*)\s*:\s*(?P<type>[^=\n,{}]+)"
)
STRUCT_PARENT_RE = re.compile(r"\bextends\s+([A-Za-z_][A-Za-z0-9_]*)")


KEYWORDS = [
    "module",
    "use",
    "export",
    "typealias",
    "namespace",
    "let",
    "imm",
    "static",
    "fn",
    "ret",
    "struct",
    "exception",
    "interface",
    "implements",
    "extends",
    "for",
    "in",
    "and",
    "or",
    "not",
    "is",
    "as",
    "if",
    "elif",
    "else",
    "do",
    "while",
    "match",
    "case",
    "default",
    "guard",
    "try",
    "catch",
    "finally",
    "throw",
    "break",
    "continue",
    "public",
    "private",
    "protected",
    "goto",
    "label",
]

BUILTIN_TYPES = [
    "Any",
    "Bool",
    "Char",
    "CSV",
    "Error",
    "Float",
    "Int",
    "Integer",
    "JSON",
    "List",
    "Map",
    "Matrix",
    "Number",
    "Null",
    "Object",
    "Set",
    "String",
    "Vector",
    "Void",
    "XML",
    "YAML",
]

STANDARD_MODULES = [
    "Bool",
    "Char",
    "Common",
    "CSV",
    "Error",
    "Float",
    "IO",
    "Int",
    "JSON",
    "List",
    "Map",
    "Math",
    "Matrix",
    "OS",
    "Path",
    "Random",
    "Set",
    "String",
    "Time",
    "Vector",
    "XML",
    "YAML",
    "Parity",
    "Types",
]

DEFAULT_AUTO_MODULES = {
    "Bool",
    "Error",
    "Float",
    "Int",
    "CSV",
    "JSON",
    "List",
    "Map",
    "Matrix",
    "Set",
    "String",
    "Vector",
    "XML",
    "YAML",
    "Parity",
    "Types",
    "Common",
}

STANDARD_MODULE_DOCS = {
    "Bool": "Boolean helpers and conversions.",
    "Char": "Character helpers and conversions.",
    "Common": "Shared standard-library helpers.",
    "CSV": "CSV document literals and row/cell editing helpers.",
    "Error": "Error and exception helpers.",
    "Float": "Floating-point numeric helpers.",
    "IO": "Input, output, file, and JSON facade.",
    "Int": "Integer numeric helpers.",
    "JSON": "Structured JSON parsing and serialization helpers.",
    "List": "List collection helpers.",
    "Map": "Key-value map collection helpers.",
    "Math": "Numeric math wrappers backed by Axiom-IC bytecode operations.",
    "Matrix": "Matrix collection and numeric helpers.",
    "OS": "Operating-system helpers for platform, environment, process, and path checks.",
    "Path": "Path composition and inspection helpers.",
    "Random": "Random number helpers.",
    "Set": "Set collection helpers.",
    "String": "String manipulation helpers.",
    "Time": "Wall-clock time and sleep helpers.",
    "Vector": "Vector collection and numeric helpers.",
    "XML": "XML document literals, DOM-style queries, and immutable editing helpers.",
    "YAML": "YAML document literals and key-value editing helpers.",
    "Parity": "Include stupid `isEven` and `isOdd` functions",
    "Types": "Type helper functions",
}

TYPE_ALIASES = {
    "Array": "List",
    "Boolean": "Bool",
    "Character": "Char",
    "Dict": "Map",
    "HTML": "XML",
    "Integer": "Int",
    "Mat": "Matrix",
    "Str": "String",
    "Vec": "Vector",
    "YML": "YAML",
}

MEMBER_TYPE_CONTAINERS = {
    "Bool": ["Bool"],
    "Char": ["Char"],
    "CSV": ["CSV"],
    "Float": ["Float"],
    "Int": ["Int"],
    "JSON": ["JSON"],
    "Any": ["Types"],
    "List": ["List"],
    "Map": ["Map"],
    "Matrix": ["Matrix"],
    "Number": ["Int", "Float"],
    "Object": ["Types"],
    "Set": ["Set"],
    "String": ["String"],
    "Vector": ["Vector"],
    "XML": ["XML"],
    "YAML": ["YAML"],
}

BYTECODE_HELPERS = {
    "bytecode": "Call an Axiom-IC opcode and return the produced value.",
    "bytecodeVoid": "Call an Axiom-IC opcode for side effects.",
    "errorNew": "Create a runtime error value.",
}

DOC_TAGS = [
    (
        "@param",
        "@param ${1:name} ${2:Type} ${3:description}${0}",
        "Document a function parameter.",
    ),
    (
        "@params",
        "@params ${1:name} ${2:Type} ${3:description}${0}",
        "Document function parameters.",
    ),
    (
        "@arg",
        "@arg ${1:name} ${2:Type} ${3:description}${0}",
        "Document a function argument.",
    ),
    (
        "@argument",
        "@argument ${1:name} ${2:Type} ${3:description}${0}",
        "Document a function argument.",
    ),
    (
        "@returns",
        "@returns ${1:Type} ${2:description}${0}",
        "Document the returned value.",
    ),
    (
        "@return",
        "@return ${1:Type} ${2:description}${0}",
        "Document the returned value.",
    ),
    (
        "@throws",
        "@throws ${1:ErrorType} ${2:description}${0}",
        "Document a thrown error.",
    ),
    (
        "@throw",
        "@throw ${1:ErrorType} ${2:description}${0}",
        "Document a thrown error.",
    ),
    (
        "@raises",
        "@raises ${1:ErrorType} ${2:description}${0}",
        "Document a raised error.",
    ),
    (
        "@example",
        "@example\n * ```axiom\n * ${1:example}\n * ```${0}",
        "Document an example.",
    ),
    ("@see", "@see ${1:Symbol}${0}", "Link to a related symbol."),
    (
        "@since",
        "@since ${1:version}${0}",
        "Document the version where this API was added.",
    ),
    ("@deprecated", "@deprecated ${1:reason}${0}", "Document a deprecated API."),
    (
        "@field",
        "@field ${1:name} ${2:Type} ${3:description}${0}",
        "Document a struct field.",
    ),
    (
        "@property",
        "@property ${1:name} ${2:Type} ${3:description}${0}",
        "Document a property.",
    ),
    (
        "@method",
        "@method ${1:name}(${2}) -> ${3:ReturnType} ${4:description}${0}",
        "Document a method.",
    ),
    ("@module", "@module ${1:Name} ${2:description}${0}", "Document a module."),
    (
        "@namespace",
        "@namespace ${1:Name} ${2:description}${0}",
        "Document a namespace.",
    ),
    ("@type", "@type ${1:Type} ${2:description}${0}", "Document a type."),
    (
        "@template",
        "@template ${1:T} ${2:description}${0}",
        "Document a generic type parameter.",
    ),
    (
        "@generic",
        "@generic ${1:T} ${2:description}${0}",
        "Document a generic type parameter.",
    ),
    ("@requires", "@requires ${1:condition}${0}", "Document a precondition."),
    ("@ensures", "@ensures ${1:condition}${0}", "Document a postcondition."),
    ("@invariant", "@invariant ${1:condition}${0}", "Document an invariant."),
    (
        "@complexity",
        "@complexity ${1:O(n)} ${2:description}${0}",
        "Document complexity.",
    ),
    ("@note", "@note ${1:note}${0}", "Add a documentation note."),
    ("@warning", "@warning ${1:warning}${0}", "Add a documentation warning."),
    ("@todo", "@todo ${1:task}${0}", "Document remaining work."),
    ("@experimental", "@experimental ${1:reason}${0}", "Mark an experimental API."),
    ("@internal", "@internal ${1:reason}${0}", "Mark an internal API."),
    ("@author", "@author ${1:name}${0}", "Document an author."),
    ("@version", "@version ${1:version}${0}", "Document a version."),
    ("@license", "@license ${1:license}${0}", "Document a license."),
]

DECORATOR_SNIPPETS = [
    ("@omitDir", "@omitDir\n${0}", "Hide a callable from dir() output."),
    (
        "@escaping",
        "@escaping\n${0}",
        "Allow a function reference to be called implicitly.",
    ),
    ("@method", "@method\n${0}", "Mark a struct function as an instance method."),
    (
        "@staticmethod",
        "@staticmethod\n${0}",
        "Mark a struct function as a static method.",
    ),
    ("@constructor", "@constructor\n${0}", "Mark a struct method as its constructor."),
    ("@property", "@property\n${0}", "Expose a method as a property."),
    ("@operator", "@operator\n${0}", "Overload an operator on a struct."),
    ("@defer", "@defer\n${0}", "Register a top-level function to run at program exit."),
    ("@entry", "@entry\n${0}", "Mark the top-level application entry function."),
    (
        "@lower",
        "@lower\n${0}",
        "Lower a stdlib wrapper to direct bytecode at call sites.",
    ),
    ("@inline", "@inline\n${0}", "Request inline compilation."),
    ("@noinline", "@noinline\n${0}", "Request non-inline compilation."),
    ("@deprecated", "@deprecated\n${0}", "Mark a declaration as deprecated."),
]

KNOWN_DECORATORS = {label[1:] for label, _, _ in DECORATOR_SNIPPETS}

SNIPPETS = [
    ("fn", "fn ${1:name}(${2}) -> ${3:Void} {\n    ${0}\n}", "Declare a function"),
    (
        "docfn",
        "/**\n * ${1:Summary}\n *\n * @arg ${2:name} ${3:Type} ${4:description}\n * @returns ${5:ReturnType} ${6:description}\n * @throws ${7:NoError} ${8:description}\n */\nfn ${9:name}(${2:name}: ${3:Type}) -> ${5:ReturnType} {\n    ${0}\n}",
        "Documented function",
    ),
    (
        "docexportfn",
        "/**\n * ${1:Summary}\n *\n * @arg ${2:name} ${3:Type} ${4:description}\n * @returns ${5:ReturnType} ${6:description}\n * @throws ${7:NoError} ${8:description}\n * @since ${9:version}\n * @see ${10:RelatedSymbol}\n */\nfn ${11:name}(${2:name}: ${3:Type}) -> ${5:ReturnType} {\n    ${0}\n}\n\nexport ${11:name}",
        "Documented exported function",
    ),
    (
        "/**fn",
        "/**\n * ${1:Summary}\n *\n * @arg ${2:name} ${3:Type} ${4:description}\n * @returns ${5:ReturnType} ${6:description}\n * @throws ${7:NoError} ${8:description}\n */\nfn ${9:name}(${2:name}: ${3:Type}) -> ${5:ReturnType} {\n    ${0}\n}",
        "Function documentation block",
    ),
    (
        "doc",
        "/**\n * ${1:Summary}\n *\n * @arg ${2:name} ${3:Type} ${4:description}\n * @returns ${5:Type} ${6:description}\n * @throws ${7:NoError} ${8:description}\n * @example\n * ```axiom\n * ${9:example}\n * ```\n * @since ${10:version}\n * @deprecated ${11:reason}\n * @see ${12:Symbol}\n */${0}",
        "Axiom docstring",
    ),
    ("/**", "/**\n * ${1:Summary}\n *\n * ${0}\n */", "Documentation comment block"),
    ("//", "// ${1:comment}${0}", "Line comment"),
    ("/*", "/*\n * ${1:comment}\n */${0}", "Block comment"),
    ("todo", "// TODO: ${1:task}${0}", "TODO comment"),
    ("fixme", "// FIXME: ${1:issue}${0}", "FIXME comment"),
    ("section", "// MARK: ${1:Section}${0}", "Section comment"),
    ("@omitDir", "@omitDir\n${0}", "Hide a callable from dir() output"),
    ("@entry", "@entry\n${0}", "Mark the top-level application entry function"),
    (
        "@lower",
        "@lower\n${0}",
        "Lower a stdlib wrapper to direct bytecode at call sites",
    ),
    (
        "lowerfn",
        "@lower\nfn ${1:name}(${2:arg}: ${3:Type}) -> ${4:ReturnType} ...${0}",
        "Declare a function lowered directly to bytecode",
    ),
    ("@operator", "@operator\n${0}", "Overload an operator on a struct"),
    (
        "opeq",
        "@operator\nfn ==(${1:lhs}: ${2:Type}, ${3:rhs}: ${2:Type}): Bool {\n    ${0:ret true}\n}",
        "Overload equality for a struct",
    ),
    (
        "entryfn",
        "@entry\nfn ${1:start}() -> Void {\n    ${0}\n}",
        "Declare an entry function",
    ),
    (
        "deferfn",
        "@defer\nfn ${1:cleanup}() -> Void {\n    ${0}\n}",
        "Declare a defer hook",
    ),
    ("char", "let ${1:ch}: Char = '${2:A}'${0}", "Declare a Char value"),
    (
        "destructure",
        "let [${1:first}, ${2:second}, ...${3:rest}] = ${4:values}${0}",
        "Destructure a list with a rest binding",
    ),
    (
        "destructuremap",
        "let {${1:key}, ${2:source}: ${3:alias}} = ${4:value}${0}",
        "Destructure map or struct fields",
    ),
    (
        "defaultdestructure",
        "let [${1:value} = ${2:defaultValue}] = ${3:values}${0}",
        "Destructure with a default value",
    ),
    (
        "spreadlist",
        "[${1:item}, ...${2:items}, ${3:last}]${0}",
        "Create a list with spread elements",
    ),
    (
        "spreadmap",
        'map {...${1:base}, "${2:key}": ${3:value}}${0}',
        "Create a map by merging another map",
    ),
    (
        "xml",
        "imm ${1:doc}: XML = xml <${2:root}>${3:{value}}</${2:root}>${0}",
        "Create an XML document literal with interpolation",
    ),
    (
        "json",
        'imm ${1:doc}: JSON = json {"${2:key}": ${3:value}}${0}',
        "Create a JSON document literal",
    ),
    (
        "yaml",
        'imm ${1:doc}: YAML = yaml "${2:key}: {${3:value}}"${0}',
        "Create a YAML document literal with interpolation",
    ),
    (
        "csv",
        'imm ${1:doc}: CSV = csv "${2:name},${3:value}\\n{${4:name}},${5:value}"${0}',
        "Create a CSV document literal with interpolation",
    ),
    (
        "@param",
        "@param ${1:name} ${2:Type} ${3:description}${0}",
        "Document a function parameter",
    ),
    (
        "@params",
        "@params ${1:name} ${2:Type} ${3:description}${0}",
        "Document function parameters",
    ),
    ("@arg", "@arg ${1:name} ${2:Type} ${3:description}${0}", "Document an argument"),
    ("@returns", "@returns ${1:Type} ${2:description}${0}", "Document a return value"),
    (
        "@throws",
        "@throws ${1:ErrorType} ${2:description}${0}",
        "Document a thrown error",
    ),
    (
        "@example",
        "@example\n * ```axiom\n * ${1:example}\n * ```${0}",
        "Document an example",
    ),
    ("@see", "@see ${1:Symbol}${0}", "Document a related symbol"),
    ("@since", "@since ${1:version}${0}", "Document when an API was added"),
    ("@deprecated", "@deprecated ${1:reason}${0}", "Document deprecation"),
    ("docarg", "@arg ${1:name} ${2:Type} ${3:description}${0}", "Document an argument"),
    ("docret", "@returns ${1:Type} ${2:description}${0}", "Document a return value"),
    (
        "docthrows",
        "@throws ${1:ErrorType} ${2:description}${0}",
        "Document a thrown error",
    ),
    (
        "docexample",
        "@example\n * ```axiom\n * ${1:example}\n * ```${0}",
        "Document an example",
    ),
    ("docdeprecated", "@deprecated ${1:reason}${0}", "Document deprecation"),
    ("docsee", "@see ${1:Symbol}${0}", "Document a related symbol"),
    ("module", "module ${1:Name}\n\n${0}", "Declare a module"),
    ("use", "use <${1:Module}>${0}", "Import a module"),
    (
        "modfile",
        "/**\n * ${1:Module summary}.\n *\n * @see ${2:RelatedSymbol}\n */\nmodule ${3:Name}\n\n${0}\n\nexport ${3:Name}",
        "Documented module file",
    ),
    (
        "struct",
        "struct ${1:Name} {\n    ${2:field}: ${3:Type}\n\n    fn ${4:method}() -> ${5:Void} {\n        ${0}\n    }\n}",
        "Declare a struct",
    ),
    (
        "docstruct",
        "/**\n * ${1:Summary}\n *\n * @field ${2:field} ${3:Type} ${4:description}\n */\nstruct ${5:Name} {\n    ${2:field}: ${3:Type}\n\n    ${0}\n}",
        "Documented struct",
    ),
    (
        "docmethod",
        "/**\n * ${1:Summary}\n *\n * @arg ${2:name} ${3:Type} ${4:description}\n * @returns ${5:ReturnType} ${6:description}\n */\n@method\nfn ${7:name}(${2:name}: ${3:Type}) -> ${5:ReturnType} {\n    ${0}\n}",
        "Documented method",
    ),
    (
        "interface",
        "interface ${1:Name} {\n    fn ${2:method}(${3}) -> ${4:ReturnType}\n}",
        "Declare an interface",
    ),
    (
        "docinterface",
        "/**\n * ${1:Summary}\n *\n * @see ${2:RelatedSymbol}\n */\ninterface ${3:Name} {\n    /**\n     * ${4:Method summary}\n     *\n     * @returns ${5:ReturnType} ${6:description}\n     */\n    fn ${7:method}(${8}) -> ${5:ReturnType}\n}",
        "Documented interface",
    ),
    ("namespace", "namespace ${1:Name} {\n    ${0}\n}", "Declare a namespace"),
    (
        "docnamespace",
        "/**\n * ${1:Summary}\n *\n * @see ${2:RelatedSymbol}\n */\nnamespace ${3:Name} {\n    ${0}\n}",
        "Documented namespace",
    ),
    ("if", "if (${1:condition}) {\n    ${0}\n}", "If statement"),
    (
        "ternary",
        "${1:condition} ? ${2:whenTrue} : ${3:whenFalse}${0}",
        "Conditional expression",
    ),
    (
        "coalesce",
        "${1:value} ?? ${2:fallback}${0}",
        "Null coalescing expression",
    ),
    (
        "pipe",
        "${1:value} |> ${2:function}${0}",
        "Pipeline expression",
    ),
    (
        "typecheck",
        "${1:value} is ${2:Type}${0}",
        "Runtime type check expression",
    ),
    (
        "cast",
        "${1:value} as ${2:Type}${0}",
        "Runtime cast expression",
    ),
    (
        "ife",
        "if (${1:condition}) {\n    ${2}\n} else {\n    ${0}\n}",
        "If/else statement",
    ),
    ("for", "for (${1:item} in ${2:items}) {\n    ${0}\n}", "For-in loop"),
    (
        "for:",
        "for (${1:item}: ${2:items}) {\n    ${0}\n}",
        "For-in loop using ':' alias",
    ),
    (
        "try",
        "try {\n    ${1}\n} catch (${2:err}) {\n    ${3}\n} finally {\n    ${0}\n}",
        "Try/catch/finally block",
    ),
    ("println", "IO.Out.printLn(${1:value})${0}", "Print a line"),
]

COMMENT_SNIPPETS = {"//", "/*", "/**", "/**fn", "todo", "fixme", "section"}


KIND_MODULE = 2
KIND_CLASS = 5
KIND_METHOD = 6
KIND_FUNCTION = 12
KIND_VARIABLE = 13
KIND_KEYWORD = 14
KIND_SNIPPET = 15
KIND_TEXT = 1
KIND_TYPE = 7
KIND_PROPERTY = 10

SYMBOL_KIND_FILE = 1
SYMBOL_KIND_MODULE = 2
SYMBOL_KIND_NAMESPACE = 3
SYMBOL_KIND_CLASS = 5
SYMBOL_KIND_METHOD = 6
SYMBOL_KIND_FUNCTION = 12
SYMBOL_KIND_VARIABLE = 13
SYMBOL_KIND_TYPE = 13

SEVERITY_ERROR = 1
SEVERITY_WARNING = 2
SEVERITY_INFO = 3


def read_message() -> dict | None:
    headers: dict[str, str] = {}
    while True:
        line = sys.stdin.buffer.readline()
        if not line:
            return None
        if line in (b"\r\n", b"\n"):
            break
        key, value = line.decode("ascii").split(":", 1)
        headers[key.lower()] = value.strip()
    length = int(headers.get("content-length", "0"))
    if length <= 0:
        return None
    return json.loads(sys.stdin.buffer.read(length).decode("utf-8"))


def send(payload: dict) -> None:
    data = json.dumps(payload, separators=(",", ":")).encode("utf-8")
    sys.stdout.buffer.write(f"Content-Length: {len(data)}\r\n\r\n".encode("ascii"))
    sys.stdout.buffer.write(data)
    sys.stdout.buffer.flush()


def respond(message_id, result=None, error=None) -> None:
    payload = {"jsonrpc": "2.0", "id": message_id}
    if error is None:
        payload["result"] = result
    else:
        payload["error"] = error
    send(payload)


def notify(method: str, params: dict) -> None:
    send({"jsonrpc": "2.0", "method": method, "params": params})


def path_to_uri(path: Path) -> str:
    return path.resolve().as_uri()


def uri_to_path(uri: str) -> Path | None:
    parsed = urlparse(uri)
    if parsed.scheme != "file":
        return None
    return Path(unquote(parsed.path))


def lsp_range(line: int, start: int, end: int) -> dict:
    return {
        "start": {"line": line, "character": start},
        "end": {"line": line, "character": end},
    }


def offset_to_position(text: str, offset: int) -> tuple[int, int]:
    line = text.count("\n", 0, offset)
    line_start = text.rfind("\n", 0, offset) + 1
    return line, offset - line_start


def position_to_offset(text: str, position: dict) -> int:
    line = position.get("line", 0)
    character = position.get("character", 0)
    offset = 0
    for _ in range(line):
        newline = text.find("\n", offset)
        if newline == -1:
            return len(text)
        offset = newline + 1
    return min(offset + character, len(text))


def line_text(text: str, line: int) -> str:
    lines = text.splitlines()
    if line < 0 or line >= len(lines):
        return ""
    return lines[line]


def word_at(text: str, position: dict) -> tuple[str, int, int]:
    line = line_text(text, position["line"])
    col = min(position["character"], len(line))
    start = col
    while start > 0 and re.match(r"[A-Za-z0-9_]", line[start - 1]):
        start -= 1
    end = col
    while end < len(line) and re.match(r"[A-Za-z0-9_]", line[end]):
        end += 1
    word = line[start:end]
    if not IDENT_RE.fullmatch(word or ""):
        return "", col, col
    return word, start, end


def clean_doc(raw: str) -> str:
    lines: list[str] = []
    for line in raw.splitlines():
        stripped = re.sub(r"^\s*\*\s?", "", line.strip())
        lines.append(stripped.rstrip())
    while lines and not lines[0]:
        lines.pop(0)
    while lines and not lines[-1]:
        lines.pop()
    return "\n".join(lines)


def doc_before(text: str, offset: int) -> str:
    prefix = text[:offset]
    match = None
    for candidate in DOC_RE.finditer(prefix):
        match = candidate
    if match is None:
        return ""
    between = prefix[match.end() :]
    if between.strip():
        return ""
    return clean_doc(match.group(1))


def module_name_for_path(path: Path) -> str:
    return path.stem


def completion_item(
    label: str,
    kind: int,
    detail: str = "",
    documentation: str = "",
    insert_text: str | None = None,
    insert_text_format: int | None = None,
    text_edit_range: dict | None = None,
    filter_text: str | None = None,
    sort_text: str | None = None,
) -> dict:
    item = {"label": label, "kind": kind}
    if detail:
        item["detail"] = detail
    if documentation:
        item["documentation"] = {"kind": "markdown", "value": documentation}
    if filter_text:
        item["filterText"] = filter_text
    if sort_text:
        item["sortText"] = sort_text
    if text_edit_range is not None:
        item["textEdit"] = {
            "range": text_edit_range,
            "newText": insert_text if insert_text is not None else label,
        }
    elif insert_text is not None:
        item["insertText"] = insert_text
    if insert_text_format is not None:
        item["insertTextFormat"] = insert_text_format
    return item


@dataclass
class Symbol:
    name: str
    kind: str
    uri: str
    line: int
    character: int
    end_character: int
    signature: str = ""
    doc: str = ""
    container: str = ""
    params: list[str] = field(default_factory=list)
    return_type: str = ""

    def location(self) -> dict:
        return {
            "uri": self.uri,
            "range": lsp_range(self.line, self.character, self.end_character),
        }

    def markdown(self) -> str:
        parts: list[str] = []
        if self.signature:
            parts.append(f"```axiom\n{self.signature}\n```")
        else:
            parts.append(f"```axiom\n{self.name}\n```")
        if self.doc:
            parts.append(self.doc)
        if self.container:
            parts.append(f"_Defined in `{self.container}`._")
        return "\n\n".join(parts)


class AxiomServer:
    def __init__(self) -> None:
        self.root = Path(os.environ.get("AXIOM_WORKTREE_ROOT", os.getcwd())).resolve()
        self.extension_root = Path(
            os.environ.get("AXIOM_ZED_EXTENSION_ROOT", os.getcwd())
        ).resolve()
        self.stdlib_root = self.root / "axiom" / "stdlib"
        self.documents: dict[str, str] = {}
        self.symbols: dict[str, list[Symbol]] = {}
        self.modules: dict[str, Symbol] = {}
        self.file_symbols: dict[str, list[Symbol]] = {}
        self.module_members: dict[str, list[Symbol]] = {}
        self.struct_fields: dict[str, list[Symbol]] = {}
        self.struct_members: dict[str, list[Symbol]] = {}
        self.struct_parents: dict[str, str] = {}

    def initialize(self, params: dict) -> dict:
        opts = params.get("initializationOptions") or {}
        if opts.get("worktreeRoot"):
            self.root = Path(opts["worktreeRoot"]).resolve()
        if opts.get("extensionRoot"):
            self.extension_root = Path(opts["extensionRoot"]).resolve()
        if opts.get("stdlibRoot"):
            self.stdlib_root = Path(opts["stdlibRoot"]).resolve()
        elif (self.root / "stdlib").exists():
            self.stdlib_root = self.root / "stdlib"
        self.reindex_all()
        return {
            "capabilities": {
                "textDocumentSync": 1,
                "hoverProvider": True,
                "definitionProvider": True,
                "referencesProvider": True,
                "renameProvider": {"prepareProvider": True},
                "documentSymbolProvider": True,
                "workspaceSymbolProvider": True,
                "documentLinkProvider": {"resolveProvider": False},
                "codeActionProvider": True,
                "documentFormattingProvider": True,
                "inlayHintProvider": True,
                "completionProvider": {
                    "resolveProvider": False,
                    "triggerCharacters": [".", "<", "@", ":", "/", "*", " "],
                },
                "signatureHelpProvider": {"triggerCharacters": ["(", ","]},
            },
            "serverInfo": {"name": "axiom-language-server", "version": "0.1.0"},
        }

    def run(self) -> None:
        while True:
            message = read_message()
            if message is None:
                break
            method = message.get("method")
            message_id = message.get("id")
            params = message.get("params") or {}
            try:
                if method == "initialize":
                    respond(message_id, self.initialize(params))
                elif method == "initialized":
                    pass
                elif method == "shutdown":
                    respond(message_id, None)
                elif method == "exit":
                    break
                elif method == "textDocument/didOpen":
                    doc = params["textDocument"]
                    self.documents[doc["uri"]] = doc.get("text", "")
                    self.reindex_all()
                    self.publish_diagnostics(doc["uri"])
                elif method == "textDocument/didChange":
                    uri = params["textDocument"]["uri"]
                    changes = params.get("contentChanges") or []
                    if changes:
                        self.documents[uri] = changes[-1].get(
                            "text", self.documents.get(uri, "")
                        )
                        self.reindex_all()
                        self.publish_diagnostics(uri)
                elif method == "textDocument/didSave":
                    uri = params["textDocument"]["uri"]
                    self.reindex_all()
                    self.publish_diagnostics(uri)
                elif method == "textDocument/hover":
                    respond(message_id, self.hover(params))
                elif method == "textDocument/definition":
                    respond(message_id, self.definition(params))
                elif method == "textDocument/references":
                    respond(message_id, self.references(params))
                elif method == "textDocument/prepareRename":
                    respond(message_id, self.prepare_rename(params))
                elif method == "textDocument/rename":
                    respond(message_id, self.rename(params))
                elif method == "textDocument/completion":
                    respond(message_id, self.completion(params))
                elif method == "completionItem/resolve":
                    respond(message_id, params)
                elif method == "textDocument/signatureHelp":
                    respond(message_id, self.signature_help(params))
                elif method == "textDocument/documentSymbol":
                    respond(message_id, self.document_symbols(params))
                elif method == "workspace/symbol":
                    respond(message_id, self.workspace_symbols(params))
                elif method == "textDocument/documentLink":
                    respond(message_id, self.document_links(params))
                elif method == "textDocument/codeAction":
                    respond(message_id, self.code_actions(params))
                elif method == "textDocument/formatting":
                    respond(message_id, self.formatting(params))
                elif method == "textDocument/inlayHint":
                    respond(message_id, self.inlay_hints(params))
                elif message_id is not None:
                    respond(message_id, None)
            except Exception as exc:  # Keep the LSP process alive for editor use.
                if message_id is not None:
                    respond(message_id, None)
                notify(
                    "window/logMessage",
                    {"type": 2, "message": f"Axiom LSP error in {method}: {exc}"},
                )

    def all_source_paths(self) -> list[Path]:
        roots: list[Path] = []
        for root in (
            self.extension_root / "standard-library",
            self.root,
            self.stdlib_root,
        ):
            if root.exists() and root.is_dir() and root not in roots:
                roots.append(root)
        paths: list[Path] = []
        seen: set[Path] = set()
        ignored_parts = {".git", "build", "target", "node_modules", "__pycache__"}
        for root in roots:
            for path in sorted(root.rglob("*.ax")):
                if ignored_parts.intersection(path.parts):
                    continue
                path = path.resolve()
                if path in seen:
                    continue
                seen.add(path)
                paths.append(path)
        return paths

    def text_for_uri(self, uri: str) -> str | None:
        if uri in self.documents:
            return self.documents[uri]
        path = uri_to_path(uri)
        if path and path.exists():
            try:
                return path.read_text(encoding="utf-8")
            except OSError:
                return None
        return None

    def reindex_all(self) -> None:
        self.symbols = {}
        self.modules = {}
        self.file_symbols = {}
        self.module_members = {}
        self.struct_fields = {}
        self.struct_members = {}
        self.struct_parents = {}
        self.seed_builtins()
        for path in self.all_source_paths():
            try:
                self.index_text(path_to_uri(path), path.read_text(encoding="utf-8"))
            except OSError:
                continue
        for uri, text in self.documents.items():
            self.index_text(uri, text)
        self.seed_standard_modules()

    def seed_builtins(self) -> None:
        builtin_root = self.extension_root / "standard-library"
        docs = {
            "Number": (
                "typealias Number = Int | Float",
                "Compiler-level numeric type accepting integers and floats.",
            ),
            "Any": (
                "typealias Any = <dynamic>",
                "Dynamic value accepted by all type checks.",
            ),
            "Void": (
                "typealias Void = <unit>",
                "Function result type for no returned value.",
            ),
            "Null": ("typealias Null = null", "Null literal type."),
            "Integer": ("typealias Integer = Int", "Integer numeric value."),
            "XML": (
                "typealias XML = <xml document>",
                "Native XML document value created with `xml <tag>{value}</tag>`.",
            ),
            "JSON": (
                "typealias JSON = <json document>",
                'Native JSON document value created with `json {...}` or `json "..."`.',
            ),
            "YAML": (
                "typealias YAML = <yaml document>",
                'Native YAML document value created with `yaml "key: {value}"`.',
            ),
            "CSV": (
                "typealias CSV = <csv document>",
                'Native CSV document value created with `csv "a,b"`.',
            ),
        }
        for name, (signature, doc) in docs.items():
            path = builtin_root / f"{name}.ax"
            symbol = Symbol(
                name=name,
                kind="typealias",
                uri=path_to_uri(path),
                line=0,
                character=0,
                end_character=len(name),
                signature=signature,
                doc=doc,
                container="Axiom builtins",
            )
            self.add_symbol(symbol)
        io_uri = (
            path_to_uri(self.stdlib_root / "IO.ax")
            if (self.stdlib_root / "IO.ax").exists()
            else path_to_uri(builtin_root / "IO.ax")
        )
        for name, doc in (
            ("In", "Compiler-provided input and parsing facade."),
            ("Out", "Compiler-provided output and serialization facade."),
        ):
            self.add_symbol(
                Symbol(
                    name=name,
                    kind="namespace",
                    uri=io_uri,
                    line=0,
                    character=0,
                    end_character=len(name),
                    signature=f"namespace IO.{name}",
                    doc=doc,
                    container="IO",
                )
            )
        for name, signature, doc in (
            (
                "print",
                "fn print(value: Any) -> Void",
                "Write a value without a trailing newline.",
            ),
            (
                "printLn",
                "fn printLn(value: Any) -> Void",
                "Write a value followed by a newline.",
            ),
            (
                "toJson",
                "fn toJson(value: Any) -> String",
                "Serialize a value to JSON text.",
            ),
            (
                "writeJson",
                "fn writeJson(path: String, value: Any) -> Void",
                "Write a value as JSON to a file.",
            ),
        ):
            self.add_symbol(
                Symbol(
                    name,
                    "fn",
                    io_uri,
                    0,
                    0,
                    len(name),
                    signature,
                    doc,
                    "Out",
                    self.parameter_names(
                        signature[signature.find("(") : signature.find(")") + 1]
                    ),
                    "Void",
                )
            )
        for name, signature, doc in (
            (
                "readJson",
                "fn readJson(path: String) -> Any",
                "Read and parse JSON from a file.",
            ),
            ("parseJson", "fn parseJson(source: String) -> Any", "Parse JSON text."),
        ):
            self.add_symbol(
                Symbol(
                    name,
                    "fn",
                    io_uri,
                    0,
                    0,
                    len(name),
                    signature,
                    doc,
                    "In",
                    self.parameter_names(
                        signature[signature.find("(") : signature.find(")") + 1]
                    ),
                    "Any",
                )
            )

    def seed_standard_modules(self) -> None:
        builtin_root = self.extension_root / "standard-library"
        for name in STANDARD_MODULES:
            if name in self.modules:
                continue
            stdlib_path = self.stdlib_root / f"{name}.ax"
            fallback_path = builtin_root / f"{name}.ax"
            path = stdlib_path if stdlib_path.exists() else fallback_path
            symbol = Symbol(
                name=name,
                kind="module",
                uri=path_to_uri(path),
                line=0,
                character=0,
                end_character=len(name),
                signature=f"module {name}",
                doc=STANDARD_MODULE_DOCS.get(
                    name, f"Standard library module `{name}`."
                ),
                container="Axiom standard library",
            )
            self.add_symbol(symbol)

    def add_symbol(self, symbol: Symbol) -> None:
        existing = self.symbols.setdefault(symbol.name, [])
        if not any(
            s.uri == symbol.uri
            and s.line == symbol.line
            and s.character == symbol.character
            for s in existing
        ):
            existing.append(symbol)
        self.file_symbols.setdefault(symbol.uri, []).append(symbol)
        if symbol.kind == "module":
            self.modules[symbol.name] = symbol
        if symbol.container:
            self.module_members.setdefault(symbol.container, []).append(symbol)

    def index_text(self, uri: str, text: str) -> None:
        module_name = ""
        module_match = MODULE_RE.search(text)
        if module_match:
            module_name = module_match.group(1)
        elif uri_to_path(uri):
            module_name = module_name_for_path(uri_to_path(uri))

        self.index_struct_fields(uri, text)

        for match in DECL_RE.finditer(text):
            kind = match.group("kind")
            name = match.group("name")
            line, character = offset_to_position(text, match.start("name"))
            end_character = character + len(name)
            signature = self.declaration_signature(text, match.start())
            doc = doc_before(text, match.start())
            return_type = ""
            params: list[str] = []
            if kind == "fn":
                fn = FUNCTION_RE.match(text, match.start())
                if fn:
                    signature = self.declaration_signature(text, fn.start())
                    params = self.parameter_names(fn.group("params") or "")
                    return_type = (
                        (fn.group("return") or "")
                        .replace("->", "")
                        .replace(":", "")
                        .strip()
                    )
            symbol = Symbol(
                name=name,
                kind=kind,
                uri=uri,
                line=line,
                character=character,
                end_character=end_character,
                signature=signature,
                doc=doc,
                container="" if kind == "module" else module_name,
                params=params,
                return_type=return_type,
            )
            existing = self.symbols.get(name, [])
            if any(s.doc and not symbol.doc for s in existing):
                continue
            self.add_symbol(symbol)

    def index_struct_fields(self, uri: str, text: str) -> None:
        for struct_match in STRUCT_BLOCK_RE.finditer(text):
            struct_name = struct_match.group("name")
            parent_match = STRUCT_PARENT_RE.search(struct_match.group("header") or "")
            if parent_match:
                self.struct_parents[struct_name] = parent_match.group(1)
            body = struct_match.group("body")
            body_start = struct_match.start("body")
            for field_match in STRUCT_FIELD_RE.finditer(body):
                field_name = field_match.group("name")
                absolute_start = body_start + field_match.start("name")
                line, character = offset_to_position(text, absolute_start)
                field_type = self.normalize_type_name(field_match.group("type"))
                signature = f"{field_name}: {field_type}" if field_type else field_name
                self.struct_fields.setdefault(struct_name, []).append(
                    Symbol(
                        name=field_name,
                        kind="field",
                        uri=uri,
                        line=line,
                        character=character,
                        end_character=character + len(field_name),
                        signature=signature,
                        doc=doc_before(text, body_start + field_match.start()),
                        container=struct_name,
                        return_type=field_type,
                    )
                )
            for method_match in FUNCTION_RE.finditer(body):
                method_name = method_match.group("name")
                absolute_start = body_start + method_match.start("name")
                line, character = offset_to_position(text, absolute_start)
                return_type = (
                    (method_match.group("return") or "")
                    .replace("->", "")
                    .replace(":", "")
                    .strip()
                )
                self.struct_members.setdefault(struct_name, []).append(
                    Symbol(
                        name=method_name,
                        kind="fn",
                        uri=uri,
                        line=line,
                        character=character,
                        end_character=character + len(method_name),
                        signature=self.declaration_signature(
                            text, body_start + method_match.start()
                        ),
                        doc=doc_before(text, body_start + method_match.start()),
                        container=struct_name,
                        params=self.parameter_names(method_match.group("params") or ""),
                        return_type=return_type,
                    )
                )

    def declaration_signature(self, text: str, offset: int) -> str:
        line_end = text.find("\n", offset)
        if line_end == -1:
            line_end = len(text)
        return text[offset:line_end].strip()

    def parameter_names(self, params_text: str) -> list[str]:
        inner = params_text.strip()
        if inner.startswith("(") and inner.endswith(")"):
            inner = inner[1:-1]
        names: list[str] = []
        for part in inner.split(","):
            part = part.strip()
            if not part or part == "*":
                continue
            name = part.split(":", 1)[0].split("=", 1)[0].strip()
            if IDENT_RE.fullmatch(name):
                names.append(name)
        return names

    def symbol_for_word(self, word: str) -> Symbol | None:
        if word in self.modules:
            return self.modules[word]
        candidates = self.symbols.get(word) or []
        if not candidates:
            return None
        candidates = sorted(
            candidates,
            key=lambda s: (
                0 if s.doc else 1,
                0 if s.kind in ("typealias", "module") else 1,
            ),
        )
        return candidates[0]

    def current_word(self, params: dict) -> tuple[str, int, int, str]:
        uri = params["textDocument"]["uri"]
        text = self.text_for_uri(uri) or ""
        word, start, end = word_at(text, params["position"])
        return word, start, end, text

    def hover(self, params: dict) -> dict | None:
        word, _, _, _ = self.current_word(params)
        symbol = self.symbol_for_word(word)
        if symbol:
            return {"contents": {"kind": "markdown", "value": symbol.markdown()}}
        helper = BYTECODE_HELPERS.get(word)
        if helper:
            return {
                "contents": {
                    "kind": "markdown",
                    "value": f"```axiom\n{word}(...)\n```\n\n{helper}",
                }
            }
        return None

    def definition(self, params: dict) -> dict | list | None:
        word, _, _, _ = self.current_word(params)
        symbol = self.symbol_for_word(word)
        if symbol:
            return symbol.location()
        return None

    def references(self, params: dict) -> list[dict]:
        word, _, _, _ = self.current_word(params)
        if not word:
            return []
        return self.find_word_locations(word)

    def prepare_rename(self, params: dict) -> dict | None:
        word, start, end, _ = self.current_word(params)
        if not word or word in KEYWORDS:
            return None
        line = params["position"]["line"]
        return lsp_range(line, start, end)

    def rename(self, params: dict) -> dict | None:
        old_name, _, _, _ = self.current_word(params)
        new_name = params.get("newName", "")
        if not old_name or not IDENT_RE.fullmatch(new_name):
            return None
        changes: dict[str, list[dict]] = {}
        for location in self.find_word_locations(old_name):
            uri = location["uri"]
            changes.setdefault(uri, []).append(
                {"range": location["range"], "newText": new_name}
            )
        return {"changes": changes}

    def find_word_locations(self, word: str) -> list[dict]:
        locations: list[dict] = []
        uris: set[str] = set(self.documents)
        for path in self.all_source_paths():
            uris.add(path_to_uri(path))
        for uri in sorted(uris):
            text = self.text_for_uri(uri)
            if text is None:
                continue
            for match in re.finditer(rf"\b{re.escape(word)}\b", text):
                line, character = offset_to_position(text, match.start())
                locations.append(
                    {
                        "uri": uri,
                        "range": lsp_range(line, character, character + len(word)),
                    }
                )
        return locations

    def completion(self, params: dict) -> dict:
        uri = params["textDocument"]["uri"]
        text = self.text_for_uri(uri) or ""
        position = params["position"]
        offset = position_to_offset(text, position)
        prefix_text = text[:offset]
        context = params.get("context") or {}
        trigger_character = context.get("triggerCharacter", "")
        items: list[dict] = []

        use_context = self.use_completion_context(text, offset, prefix_text, position)
        if use_context:
            return {
                "isIncomplete": False,
                "items": self.module_completion_items(use_context),
            }

        doc_tag_range = self.doc_tag_completion_range(
            text, offset, prefix_text, position
        )
        if doc_tag_range:
            return {
                "isIncomplete": False,
                "items": self.doc_tag_completion_items(doc_tag_range),
            }

        decorator_range = self.decorator_completion_range(prefix_text, position)
        if decorator_range:
            return {
                "isIncomplete": False,
                "items": self.decorator_completion_items(decorator_range),
            }

        if trigger_character == " ":
            return {"isIncomplete": False, "items": []}

        comment_range = self.comment_completion_range(prefix_text, position)
        if comment_range:
            for label, body, description in SNIPPETS:
                if label in COMMENT_SNIPPETS:
                    items.append(
                        completion_item(
                            label,
                            KIND_SNIPPET,
                            description,
                            description,
                            body,
                            2,
                            comment_range,
                        )
                    )
            return {"isIncomplete": False, "items": items}

        member_context = self.member_context_before(prefix_text, position)
        if member_context:
            member_base, member_partial, member_range = member_context
            items = self.member_completion_items(
                member_base, member_partial, text, offset, member_range
            )
            return {"isIncomplete": False, "items": items}

        for label, body, description in SNIPPETS:
            items.append(
                completion_item(label, KIND_SNIPPET, description, description, body, 2)
            )
        for keyword in KEYWORDS:
            items.append(completion_item(keyword, KIND_KEYWORD, "Axiom keyword"))
        for type_name in BUILTIN_TYPES:
            symbol = self.symbol_for_word(type_name)
            items.append(
                completion_item(
                    type_name, KIND_TYPE, "Axiom type", symbol.doc if symbol else ""
                )
            )
        for name, symbols in sorted(self.symbols.items()):
            symbol = self.modules.get(name) or symbols[0]
            kind = self.completion_kind(symbol)
            items.append(completion_item(name, kind, symbol.signature, symbol.doc))
        for helper, doc in BYTECODE_HELPERS.items():
            items.append(
                completion_item(
                    helper,
                    KIND_FUNCTION,
                    "Axiom compiler intrinsic",
                    doc,
                    f'{helper}("${{1:OPCODE}}", ${{2:args}})$0',
                    2,
                )
            )
        return {"isIncomplete": False, "items": items}

    def module_completion_items(self, context: dict | None = None) -> list[dict]:
        items: list[dict] = []
        context = context or {}
        use_angle_label = context.get("label_angle", False)
        text_edit_range = context.get("range")
        insert_style = context.get("insert_style", "name")
        filter_prefix = context.get("filter_prefix", "")
        for index, (module, symbol) in enumerate(sorted(self.modules.items())):
            detail = symbol.signature or f"module {module}"
            documentation = symbol.doc or STANDARD_MODULE_DOCS.get(
                module, f"Import module `{module}`."
            )
            label = f"<{module}>" if use_angle_label else module
            if insert_style == "bracketed":
                insert_text = f"<{module}>"
            elif insert_style == "bracketed-with-space":
                insert_text = f" <{module}>"
            elif insert_style == "name-with-close":
                insert_text = f"{module}>"
            else:
                insert_text = module
            filter_text = (
                f"{filter_prefix}{module}>"
                if filter_prefix == "<"
                else (f"{filter_prefix}{module}" if filter_prefix else label)
            )
            items.append(
                completion_item(
                    label,
                    KIND_MODULE,
                    detail,
                    documentation,
                    insert_text,
                    None,
                    text_edit_range,
                    filter_text,
                    f"000{index:04d}",
                )
            )
        return items

    def use_completion_context(
        self, text: str, offset: int, prefix_text: str, position: dict
    ) -> dict | None:
        line_prefix = prefix_text.rsplit("\n", 1)[-1]
        angle = re.search(r"\buse\s*<\s*([A-Za-z_./\\-]*)$", line_prefix)
        if angle:
            partial = angle.group(1)
            start = max(0, position["character"] - len(partial))
            closing_after_cursor = text[offset : offset + 1] == ">"
            return {
                "range": lsp_range(position["line"], start, position["character"]),
                "label_angle": True,
                "insert_style": "name" if closing_after_cursor else "name-with-close",
                "filter_prefix": "<",
            }
        bare = re.search(r"\buse(?P<ws>\s*)$", line_prefix)
        if bare:
            return {
                "range": lsp_range(
                    position["line"], position["character"], position["character"]
                ),
                "label_angle": True,
                "insert_style": "bracketed"
                if bare.group("ws")
                else "bracketed-with-space",
                "filter_prefix": "<",
            }
        return None

    def doc_tag_completion_items(self, text_edit_range: dict) -> list[dict]:
        items: list[dict] = []
        for index, (label, body, description) in enumerate(DOC_TAGS):
            items.append(
                completion_item(
                    label,
                    KIND_SNIPPET,
                    description,
                    description,
                    body,
                    2,
                    text_edit_range,
                    label,
                    f"100{index:04d}",
                )
            )
        return items

    def decorator_completion_items(self, text_edit_range: dict) -> list[dict]:
        items: list[dict] = []
        for index, (label, body, description) in enumerate(DECORATOR_SNIPPETS):
            items.append(
                completion_item(
                    label,
                    KIND_SNIPPET,
                    description,
                    description,
                    body,
                    2,
                    text_edit_range,
                    label,
                    f"090{index:04d}",
                )
            )
        return items

    def decorator_completion_range(
        self, prefix_text: str, position: dict
    ) -> dict | None:
        line_prefix = prefix_text.rsplit("\n", 1)[-1]
        match = re.search(r"^\s*@([A-Za-z]*)$", line_prefix)
        if not match:
            return None
        start = line_prefix.rfind("@")
        if start < 0:
            return None
        return lsp_range(position["line"], start, position["character"])

    def doc_tag_completion_range(
        self, text: str, offset: int, prefix_text: str, position: dict
    ) -> dict | None:
        if not self.in_doc_comment(text, offset):
            return None
        line_prefix = prefix_text.rsplit("\n", 1)[-1]
        match = re.search(r"(^|\s\*?\s*)@([A-Za-z]*)$", line_prefix)
        if not match:
            return None
        start = line_prefix.rfind("@")
        if start < 0:
            return None
        return lsp_range(position["line"], start, position["character"])

    def in_doc_comment(self, text: str, offset: int) -> bool:
        prefix = text[:offset]
        return prefix.rfind("/**") > prefix.rfind("*/")

    def comment_completion_range(self, prefix_text: str, position: dict) -> dict | None:
        for prefix in ("/**", "/*", "//", "/"):
            if not prefix_text.endswith(prefix):
                continue
            start = max(0, position["character"] - len(prefix))
            return lsp_range(position["line"], start, position["character"])
        return None

    def member_context_before(
        self, prefix_text: str, position: dict
    ) -> tuple[str, str, dict] | None:
        match = re.search(
            r"([A-Za-z_][A-Za-z0-9_]*)\.([A-Za-z_][A-Za-z0-9_]*)?$",
            prefix_text,
        )
        if not match:
            return None
        base = match.group(1)
        partial = match.group(2) or ""
        start = max(0, position["character"] - len(partial))
        return base, partial, lsp_range(position["line"], start, position["character"])

    def member_completion_items(
        self,
        base: str,
        partial: str,
        text: str,
        offset: int,
        text_edit_range: dict | None = None,
    ) -> list[dict]:
        symbols: list[Symbol] = []
        symbols.extend(self.module_member_symbols(base))

        inferred_type = self.infer_variable_type(base, text, offset)
        for container in self.member_containers_for_type(inferred_type):
            symbols.extend(self.type_member_symbols(container))
        if inferred_type:
            symbols.extend(self.struct_fields.get(inferred_type, []))
            symbols.extend(self.struct_member_symbols(inferred_type))
            if self.struct_extends(inferred_type, "Object"):
                symbols.extend(self.type_member_symbols("Types"))

        items: list[dict] = []
        seen: set[tuple[str, str]] = set()
        for symbol in symbols:
            if partial and not symbol.name.lower().startswith(partial.lower()):
                continue
            key = (symbol.name, symbol.signature)
            if key in seen:
                continue
            seen.add(key)
            kind = KIND_METHOD if symbol.kind == "fn" else KIND_PROPERTY
            insert_text = self.member_insert_text(symbol)
            insert_format = 2 if insert_text and "$" in insert_text else None
            items.append(
                completion_item(
                    symbol.name,
                    kind,
                    symbol.signature,
                    symbol.doc,
                    insert_text,
                    insert_format,
                    text_edit_range,
                    symbol.name,
                )
            )
        return items

    def module_member_symbols(self, container: str) -> list[Symbol]:
        symbols = self.module_members.get(container, [])
        if symbols:
            return symbols

        module_symbol = self.modules.get(container)
        candidate_paths: list[Path] = []
        if module_symbol:
            module_path = uri_to_path(module_symbol.uri)
            if module_path:
                candidate_paths.append(module_path)
        candidate_paths.extend(
            [
                self.stdlib_root / f"{container}.ax",
                self.extension_root / "standard-library" / f"{container}.ax",
            ]
        )

        for path in candidate_paths:
            if not path.exists():
                continue
            try:
                self.index_text(path_to_uri(path), path.read_text(encoding="utf-8"))
            except OSError:
                continue
            symbols = self.module_members.get(container, [])
            if symbols:
                return symbols
        return []

    def type_member_symbols(self, container: str) -> list[Symbol]:
        symbols = self.module_member_symbols(container)
        return [
            symbol
            for symbol in symbols
            if symbol.kind != "fn" or (symbol.params and symbol.params[0] == "self")
        ]

    def struct_member_symbols(self, struct_name: str) -> list[Symbol]:
        symbols: list[Symbol] = []
        seen: set[str] = set()
        current = struct_name
        while current and current not in seen:
            seen.add(current)
            symbols.extend(self.struct_members.get(current, []))
            current = self.struct_parents.get(current, "")
        return symbols

    def struct_extends(self, struct_name: str, ancestor: str) -> bool:
        seen: set[str] = set()
        current = struct_name
        while current and current not in seen:
            if current == ancestor:
                return True
            seen.add(current)
            current = self.struct_parents.get(current, "")
        return False

    def member_insert_text(self, symbol: Symbol) -> str | None:
        if symbol.kind != "fn":
            return symbol.name
        params = (
            symbol.params[1:]
            if symbol.params and symbol.params[0] == "self"
            else symbol.params
        )
        if not params:
            return f"{symbol.name}()$0"
        placeholders = [
            f"${{{index}:{name}}}" for index, name in enumerate(params, start=1)
        ]
        return f"{symbol.name}({', '.join(placeholders)})$0"

    def member_containers_for_type(self, type_name: str) -> list[str]:
        if not type_name:
            return []
        normalized = self.normalize_type_name(type_name)
        if not normalized:
            return []
        return MEMBER_TYPE_CONTAINERS.get(
            normalized, [normalized] if normalized in self.module_members else []
        )

    def infer_variable_type(
        self, name: str, text: str, offset: int, seen: set[str] | None = None
    ) -> str:
        if seen is None:
            seen = set()
        if name in seen:
            return ""
        seen.add(name)

        latest: re.Match[str] | None = None
        for match in VARIABLE_DECL_RE.finditer(text[:offset]):
            if match.group("name") == name:
                latest = match
        if latest is None:
            return ""

        annotated_type = latest.group("type") or ""
        if annotated_type:
            return self.normalize_type_name(annotated_type)

        initializer = latest.group("value") or ""
        inferred = self.infer_initializer_type(initializer)
        if inferred:
            return inferred

        alias_match = re.match(
            r"\s*([A-Za-z_][A-Za-z0-9_]*)\s*(?:$|[);,])", initializer
        )
        if alias_match:
            return self.infer_variable_type(
                alias_match.group(1), text, latest.start(), seen
            )
        return ""

    def infer_initializer_type(self, initializer: str) -> str:
        expr = initializer.strip()
        if not expr:
            return ""
        expr = re.sub(r"\s*(?:;|//.*)$", "", expr).strip()
        lowered = expr.lower()
        if re.match(r"xml\b", lowered):
            return "XML"
        if re.match(r"json\b", lowered):
            return "JSON"
        if re.match(r"yaml\b", lowered):
            return "YAML"
        if re.match(r"csv\b", lowered):
            return "CSV"
        if re.match(r"mat\b|\bmatrix\s*\(", expr):
            return "Matrix"
        if re.match(r"vec\b|\bvector\s*\(", expr):
            return "Vector"
        if re.match(r"map\b", expr) or expr.startswith("{"):
            return "Map"
        if re.match(r"set\b", expr):
            return "Set"
        if expr.startswith("["):
            return "List"
        if expr.startswith('"') or expr.startswith("'"):
            return "Char" if expr.startswith("'") else "String"
        if lowered.startswith("true") or lowered.startswith("false"):
            return "Bool"
        if re.match(r"[+-]?\d(?:_?\d)*\.\d(?:_?\d)*(?:[eE][+-]?\d(?:_?\d)*)?\b", expr):
            return "Float"
        if re.match(
            r"[+-]?(?:0[xX][0-9A-Fa-f](?:_?[0-9A-Fa-f])*|0[bB][01](?:_?[01])*|0[oO][0-7](?:_?[0-7])*|\d(?:_?\d)*)\b",
            expr,
        ):
            return "Int"
        constructor = re.match(r"([A-Z][A-Za-z0-9_]*)\s*(?:\{|\(|$)", expr)
        if constructor:
            return self.normalize_type_name(constructor.group(1))
        return ""

    def normalize_type_name(self, type_text: str) -> str:
        text = type_text.strip()
        if not text:
            return ""
        text = re.sub(r"\s*(?:;|//.*)$", "", text).strip()
        text = text.rstrip("?")
        if "|" in text:
            parts = [self.normalize_type_name(part) for part in text.split("|")]
            parts = [part for part in parts if part]
            if not parts:
                return ""
            first = parts[0]
            return first if all(part == first for part in parts) else ""
        if text.startswith("["):
            return "List"
        match = re.match(r"([A-Za-z_][A-Za-z0-9_]*)", text)
        if not match:
            return ""
        name = match.group(1)
        return TYPE_ALIASES.get(name, name)

    def completion_kind(self, symbol: Symbol) -> int:
        if symbol.kind == "fn":
            return KIND_FUNCTION
        if symbol.kind in ("struct", "exception", "interface"):
            return KIND_CLASS
        if symbol.kind == "module":
            return KIND_MODULE
        if symbol.kind == "namespace":
            return KIND_MODULE
        if symbol.kind == "typealias":
            return KIND_TYPE
        return KIND_VARIABLE

    def signature_help(self, params: dict) -> dict | None:
        uri = params["textDocument"]["uri"]
        text = self.text_for_uri(uri) or ""
        offset = position_to_offset(text, params["position"])
        call_name, active_parameter = self.call_context(text, offset)
        if not call_name:
            return None
        candidates = self.symbols.get(call_name, [])
        signatures: list[dict] = []
        for symbol in candidates:
            if symbol.kind != "fn":
                continue
            signatures.append(
                {
                    "label": symbol.signature or f"{symbol.name}(...)",
                    "documentation": {"kind": "markdown", "value": symbol.doc}
                    if symbol.doc
                    else None,
                    "parameters": [{"label": p} for p in symbol.params],
                }
            )
        if not signatures:
            return None
        return {
            "signatures": signatures,
            "activeSignature": 0,
            "activeParameter": active_parameter,
        }

    def call_context(self, text: str, offset: int) -> tuple[str, int]:
        depth = 0
        active_parameter = 0
        for i in range(offset - 1, -1, -1):
            ch = text[i]
            if ch == ")":
                depth += 1
            elif ch == "(":
                if depth == 0:
                    before = text[:i].rstrip()
                    match = re.search(r"([A-Za-z_][A-Za-z0-9_]*)$", before)
                    return (match.group(1), active_parameter) if match else ("", 0)
                depth -= 1
            elif ch == "," and depth == 0:
                active_parameter += 1
        return "", 0

    def document_symbols(self, params: dict) -> list[dict]:
        uri = params["textDocument"]["uri"]
        symbols = self.file_symbols.get(uri, [])
        out: list[dict] = []
        for symbol in symbols:
            kind = self.symbol_kind(symbol)
            rng = lsp_range(
                symbol.line,
                symbol.character,
                max(symbol.end_character, symbol.character + len(symbol.name)),
            )
            out.append(
                {
                    "name": symbol.name,
                    "kind": kind,
                    "range": rng,
                    "selectionRange": rng,
                    "detail": symbol.signature,
                }
            )
        return out

    def workspace_symbols(self, params: dict) -> list[dict]:
        query = (params.get("query") or "").lower()
        out: list[dict] = []
        for symbols in self.symbols.values():
            for symbol in symbols:
                if query and query not in symbol.name.lower():
                    continue
                out.append(
                    {
                        "name": symbol.name,
                        "kind": self.symbol_kind(symbol),
                        "location": symbol.location(),
                        "containerName": symbol.container,
                    }
                )
        return out[:250]

    def symbol_kind(self, symbol: Symbol) -> int:
        if symbol.kind == "module":
            return SYMBOL_KIND_MODULE
        if symbol.kind == "namespace":
            return SYMBOL_KIND_NAMESPACE
        if symbol.kind in ("struct", "exception", "interface"):
            return SYMBOL_KIND_CLASS
        if symbol.kind == "fn":
            return SYMBOL_KIND_FUNCTION
        if symbol.kind == "typealias":
            return SYMBOL_KIND_TYPE
        return SYMBOL_KIND_VARIABLE

    def document_links(self, params: dict) -> list[dict]:
        uri = params["textDocument"]["uri"]
        text = self.text_for_uri(uri) or ""
        links: list[dict] = []
        for match in USE_RE.finditer(text):
            module_name = match.group(1).replace("\\", "/").split("/")[-1]
            target = self.modules.get(module_name)
            if not target:
                continue
            line, character = offset_to_position(text, match.start(1))
            links.append(
                {
                    "range": lsp_range(
                        line, character, character + len(match.group(1))
                    ),
                    "target": target.uri,
                    "tooltip": f"Open module {module_name}",
                }
            )
        for match in re.finditer(r"@see\s+([A-Za-z_][A-Za-z0-9_]*)", text):
            symbol = self.symbol_for_word(match.group(1))
            if not symbol:
                continue
            line, character = offset_to_position(text, match.start(1))
            links.append(
                {
                    "range": lsp_range(
                        line, character, character + len(match.group(1))
                    ),
                    "target": symbol.uri,
                    "tooltip": f"Open {symbol.name}",
                }
            )
        return links

    def publish_diagnostics(self, uri: str) -> None:
        text = self.text_for_uri(uri) or ""
        diagnostics = self.lightweight_diagnostics(uri, text)
        notify(
            "textDocument/publishDiagnostics", {"uri": uri, "diagnostics": diagnostics}
        )

    def imported_modules(self, text: str) -> set[str]:
        return {
            match.group(1).replace("\\", "/").split("/")[-1]
            for match in USE_RE.finditer(text)
        }

    def import_insert_position(self, text: str) -> dict:
        insert_line = 0
        lines = text.splitlines()
        for index, line in enumerate(lines):
            if re.match(r"\s*(module\b|use\s*<)", line):
                insert_line = index + 1
                continue
            if line.strip() == "" or line.lstrip().startswith("//"):
                continue
            break
        return {"line": insert_line, "character": 0}

    def import_text_edit(self, text: str, module_name: str) -> dict:
        position = self.import_insert_position(text)
        prefix = "" if position["line"] == 0 else ""
        return {
            "range": {"start": position, "end": position},
            "newText": f"{prefix}use <{module_name}>\n",
        }

    def type_module_for_member_call(
        self, text: str, offset: int, base: str, member: str
    ) -> str:
        inferred_type = self.infer_variable_type(base, text, offset)
        for container in self.member_containers_for_type(inferred_type):
            if any(
                symbol.name == member
                for symbol in self.module_members.get(container, [])
            ):
                return container
        return ""

    def lightweight_diagnostics(self, uri: str, text: str) -> list[dict]:
        diagnostics: list[dict] = []
        stack: list[tuple[str, int, int]] = []
        pairs = {"(": ")", "[": "]", "{": "}"}
        closing = {")": "(", "]": "[", "}": "{"}
        in_string = False
        escaped = False
        for offset, ch in enumerate(text):
            line, character = offset_to_position(text, offset)
            if in_string:
                if escaped:
                    escaped = False
                elif ch == "\\":
                    escaped = True
                elif ch == '"':
                    in_string = False
                continue
            if ch == '"':
                in_string = True
                continue
            if ch in pairs:
                stack.append((ch, line, character))
            elif ch in closing:
                if not stack or stack[-1][0] != closing[ch]:
                    diagnostics.append(
                        self.diagnostic(
                            line,
                            character,
                            character + 1,
                            f"Unmatched `{ch}`",
                            SEVERITY_ERROR,
                        )
                    )
                else:
                    stack.pop()
        for open_ch, line, character in stack[-10:]:
            diagnostics.append(
                self.diagnostic(
                    line,
                    character,
                    character + 1,
                    f"Unclosed `{open_ch}`",
                    SEVERITY_ERROR,
                )
            )

        seen: dict[str, tuple[int, int]] = {}
        for match in DECL_RE.finditer(text):
            name = match.group("name")
            kind = match.group("kind")
            if kind in ("module",):
                continue
            line, character = offset_to_position(text, match.start("name"))
            if name in seen:
                diagnostics.append(
                    self.diagnostic(
                        line,
                        character,
                        character + len(name),
                        f"Duplicate declaration `{name}` in this file",
                        SEVERITY_WARNING,
                    )
                )
            else:
                seen[name] = (line, character)

        for match in USE_RE.finditer(text):
            module_name = match.group(1).replace("\\", "/").split("/")[-1]
            if module_name not in self.modules:
                line, character = offset_to_position(text, match.start(1))
                diagnostics.append(
                    self.diagnostic(
                        line,
                        character,
                        character + len(match.group(1)),
                        f"Unknown Axiom module `{module_name}`",
                        SEVERITY_WARNING,
                        code="unknown-module",
                        data={"module": module_name},
                    )
                )

        for match in re.finditer(r"(?m)^\s*@([A-Za-z_][A-Za-z0-9_]*)", text):
            name = match.group(1)
            if name not in KNOWN_DECORATORS:
                line, character = offset_to_position(text, match.start(1))
                diagnostics.append(
                    self.diagnostic(
                        line,
                        character - 1 if character > 0 else character,
                        character + len(name),
                        f"Unknown Axiom decorator `@{name}`",
                        SEVERITY_WARNING,
                        code="unknown-decorator",
                        data={"decorator": name},
                    )
                )

        imports = self.imported_modules(text)
        for match in re.finditer(
            r"\b([A-Za-z_][A-Za-z0-9_]*)\.([A-Za-z_][A-Za-z0-9_]*)\s*\(", text
        ):
            base, member = match.group(1), match.group(2)
            module_name = self.type_module_for_member_call(
                text, match.start(), base, member
            )
            if (
                module_name
                and module_name in STANDARD_MODULES
                and module_name not in imports
                and module_name not in DEFAULT_AUTO_MODULES
            ):
                line, character = offset_to_position(text, match.start(2))
                diagnostics.append(
                    self.diagnostic(
                        line,
                        character,
                        character + len(member),
                        f"Method `{member}` is provided by module `{module_name}`; add `use <{module_name}>`",
                        SEVERITY_WARNING,
                        code="missing-module-import",
                        data={"module": module_name},
                    )
                )
        return diagnostics

    def diagnostic(
        self,
        line: int,
        start: int,
        end: int,
        message: str,
        severity: int,
        code: str | None = None,
        data: dict | None = None,
    ) -> dict:
        diagnostic = {
            "range": lsp_range(line, start, end),
            "severity": severity,
            "source": "axiom-lsp",
            "message": message,
        }
        if code:
            diagnostic["code"] = code
        if data:
            diagnostic["data"] = data
        return diagnostic

    def code_actions(self, params: dict) -> list[dict]:
        uri = params["textDocument"]["uri"]
        text = self.text_for_uri(uri) or ""
        actions: list[dict] = []
        diagnostics = (params.get("context") or {}).get("diagnostics") or []
        for diagnostic in diagnostics:
            data = diagnostic.get("data") or {}
            code = diagnostic.get("code")
            if code == "missing-module-import":
                module_name = data.get("module", "")
                if module_name:
                    actions.append(
                        {
                            "title": f"Add use <{module_name}>",
                            "kind": "quickfix",
                            "diagnostics": [diagnostic],
                            "edit": {
                                "changes": {
                                    uri: [self.import_text_edit(text, module_name)]
                                }
                            },
                        }
                    )
            elif code == "unknown-module":
                wanted = data.get("module", "")
                suggestions = self.closest_modules(wanted)
                for module_name in suggestions:
                    actions.append(
                        {
                            "title": f"Replace with use <{module_name}>",
                            "kind": "quickfix",
                            "diagnostics": [diagnostic],
                            "edit": {
                                "changes": {
                                    uri: [
                                        {
                                            "range": diagnostic["range"],
                                            "newText": module_name,
                                        }
                                    ]
                                }
                            },
                        }
                    )
            elif code == "unknown-decorator":
                wanted = data.get("decorator", "")
                for decorator in self.closest_decorators(wanted):
                    actions.append(
                        {
                            "title": f"Replace with @{decorator}",
                            "kind": "quickfix",
                            "diagnostics": [diagnostic],
                            "edit": {
                                "changes": {
                                    uri: [
                                        {
                                            "range": diagnostic["range"],
                                            "newText": f"@{decorator}",
                                        }
                                    ]
                                }
                            },
                        }
                    )
        return actions

    def closest_modules(self, name: str) -> list[str]:
        if not name:
            return []
        lowered = name.lower()
        scored = sorted(
            self.modules, key=lambda module: self.edit_distance(lowered, module.lower())
        )
        return scored[:3]

    def closest_decorators(self, name: str) -> list[str]:
        if not name:
            return []
        lowered = name.lower()
        return sorted(
            KNOWN_DECORATORS,
            key=lambda decorator: self.edit_distance(lowered, decorator.lower()),
        )[:3]

    def edit_distance(self, lhs: str, rhs: str) -> int:
        previous = list(range(len(rhs) + 1))
        for i, left_ch in enumerate(lhs, 1):
            current = [i]
            for j, right_ch in enumerate(rhs, 1):
                current.append(
                    min(
                        previous[j] + 1,
                        current[j - 1] + 1,
                        previous[j - 1] + (0 if left_ch == right_ch else 1),
                    )
                )
            previous = current
        return previous[-1]

    def formatting(self, params: dict) -> list[dict]:
        uri = params["textDocument"]["uri"]
        text = self.text_for_uri(uri) or ""
        formatted = self.format_text(text)
        if formatted == text:
            return []
        text_lines = text.splitlines()
        end_line = max(0, len(text_lines) - 1)
        end_character = len(text_lines[-1]) if text_lines else 0
        return [
            {
                "range": {
                    "start": {"line": 0, "character": 0},
                    "end": {"line": end_line, "character": end_character},
                },
                "newText": formatted,
            }
        ]

    def format_text(self, text: str) -> str:
        lines = text.splitlines()
        formatted: list[str] = []
        indent = 0
        in_doc = False
        for raw_line in lines:
            stripped = raw_line.strip()
            if not stripped:
                formatted.append("")
                continue
            if stripped.startswith("*/"):
                in_doc = False
            if not in_doc and stripped.startswith("}"):
                indent = max(0, indent - 1)
            if (
                in_doc
                and not stripped.startswith("*")
                and not stripped.startswith("*/")
            ):
                stripped = "* " + stripped
            formatted.append((" " * (indent * 4)) + stripped)
            if stripped.startswith("/**") and "*/" not in stripped:
                in_doc = True
            if not in_doc and stripped.endswith("{"):
                indent += 1
            if stripped.endswith("*/"):
                in_doc = False
        suffix = "\n" if text.endswith("\n") else ""
        return "\n".join(formatted) + suffix

    def inlay_hints(self, params: dict) -> list[dict]:
        uri = params["textDocument"]["uri"]
        text = self.text_for_uri(uri) or ""
        hints: list[dict] = []
        for match in VARIABLE_DECL_RE.finditer(text):
            if match.group("type"):
                continue
            value = match.group("value") or ""
            inferred = self.infer_initializer_type(value)
            if not inferred:
                continue
            line, character = offset_to_position(text, match.end("name"))
            hints.append(
                {
                    "position": {"line": line, "character": character},
                    "label": f": {inferred}",
                    "kind": 1,
                    "paddingLeft": True,
                    "tooltip": f"Inferred Axiom type `{inferred}`",
                }
            )
        return hints[:200]


if __name__ == "__main__":
    AxiomServer().run()
