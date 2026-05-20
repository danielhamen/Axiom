((comment) @comment.doc
  (#match? @comment.doc "^/\\*\\*"))

(comment) @comment

[
  "module"
  "use"
  "export"
  "typealias"
  "namespace"
  "let"
  "imm"
  "static"
  "fn"
  "ret"
  "struct"
  "exception"
  "interface"
  "implements"
  "extends"
  "for"
  "in"
  "if"
  "elif"
  "else"
  "do"
  "while"
  "match"
  "case"
  "default"
  "guard"
  "try"
  "catch"
  "finally"
  "throw"
  "public"
  "private"
  "protected"
  "goto"
  "label"
] @keyword

[
  (break_statement)
  (continue_statement)
] @keyword

[
  "map"
  "set"
  "vec"
  "mat"
] @constructor

(boolean) @boolean

(null) @constant.builtin

(string) @string
(integer) @number
(float) @number

((identifier) @variable
  (#set! "priority" 90))

(decorator
  "@" @punctuation.special
  name: (identifier) @attribute
  (#set! "priority" 110))

(decorator
  name: (identifier) @attribute.builtin
  (#any-of? @attribute.builtin
    "constructor"
    "defer"
    "deprecated"
    "entry"
    "escaping"
    "inline"
    "lower"
    "method"
    "noinline"
    "omitDir"
    "property"
    "staticmethod")
  (#set! "priority" 120))

(module_declaration
  name: (module_path) @module
  (#set! "priority" 115))

(use_declaration
  path: (module_path) @module
  (#set! "priority" 115))

(export_declaration
  name: (qualified_identifier) @constant)

(typealias_declaration
  name: (identifier) @type.definition
  (#set! "priority" 120))

(type
  name: (qualified_identifier) @type
  (#set! "priority" 115))

(namespace_declaration
  name: (identifier) @namespace
  (#set! "priority" 115))

(function_declaration
  name: (identifier) @function.definition
  (#set! "priority" 120))

(function_expression
  "=>" @operator)

(interface_method
  name: (identifier) @function.method
  (#set! "priority" 120))

(struct_declaration
  name: (identifier) @type.definition
  (#set! "priority" 120))

(exception_declaration
  name: (identifier) @type.definition
  (#set! "priority" 120))

(interface_declaration
  name: (identifier) @type.definition
  (#set! "priority" 120))

(struct_field
  name: (identifier) @property
  (#set! "priority" 120))

(variable_declaration
  name: (identifier) @variable.definition
  (#set! "priority" 120))

(parameter
  name: (identifier) @variable.parameter
  (#set! "priority" 120))

(for_in_statement
  binding: (identifier) @variable.parameter
  (#set! "priority" 120))

(call_expression
  function: (identifier) @function.call
  (#set! "priority" 115))

(implicit_call_expression
  function: (identifier) @function.call
  (#set! "priority" 115))

(call_expression
  function: (member_expression
    property: (identifier) @function.method.call)
  (#set! "priority" 125))

(implicit_call_expression
  function: (member_expression
    property: (identifier) @function.method.call)
  (#set! "priority" 125))

(generator_clause
  binding: (identifier) @variable.parameter)

(member_expression
  property: (identifier) @property
  (#set! "priority" 110))

(label_statement
  name: (identifier) @label)

(goto_statement
  name: (identifier) @label)

[
  "="
  "+="
  "-="
  "*="
  "/="
  "%="
  "+"
  "-"
  "*"
  "/"
  "%"
  "!"
  "=="
  "!="
  "<"
  "<="
  ">"
  ">="
  "&&"
  "||"
  ".."
  "..."
  "::"
  "->"
  "=>"
] @operator

[
  "("
  ")"
  "["
  "]"
  "{"
  "}"
  "<"
  ">"
] @punctuation.bracket

[
  "."
  ","
  ":"
] @punctuation.delimiter
