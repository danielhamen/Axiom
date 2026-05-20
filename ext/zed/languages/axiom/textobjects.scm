(function_declaration
  body: (block) @function.inside) @function.around

(struct_declaration
  body: (struct_body) @class.inside) @class.around

(interface_declaration
  body: (interface_body) @class.inside) @class.around

(namespace_declaration
  body: (declaration_block) @class.inside) @class.around

(function_expression
  body: (block) @function.inside) @function.around
