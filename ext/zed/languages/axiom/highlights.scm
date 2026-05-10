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
  "while"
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

(boolean) @boolean

(null) @constant.builtin

(string) @string
(integer) @number
(float) @number

(decorator
  "@" @punctuation.special
  name: (identifier) @attribute)

(module_declaration
  name: (module_path) @namespace)

(use_declaration
  path: (module_path) @namespace)

(export_declaration
  name: (qualified_identifier) @constant)

(typealias_declaration
  name: (identifier) @type)

(type
  name: (qualified_identifier) @type)

(namespace_declaration
  name: (identifier) @namespace)

(function_declaration
  name: (identifier) @function)

(interface_method
  name: (identifier) @function.method)

(struct_declaration
  name: (identifier) @type)

(exception_declaration
  name: (identifier) @type)

(interface_declaration
  name: (identifier) @type)

(struct_field
  name: (identifier) @property)

(parameter
  name: (identifier) @variable.parameter)

(call_expression
  function: (identifier) @function.call)

(call_expression
  function: (member_expression
    property: (identifier) @function.method.call))

(call_argument
  name: (identifier) @variable.parameter)

(member_expression
  property: (identifier) @property)

(label_statement
  name: (identifier) @label)

(goto_statement
  name: (identifier) @label)

(identifier) @variable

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
