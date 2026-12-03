; Comments
(comment) @comment
(block_comment) @comment.block

((block_comment) @comment.doc
  (#match? @comment.doc "^##\\("))

; Package & imports
(package_declaration
  "package" @keyword)

(import_statement
  "import" @keyword.import
  "to" @keyword.import)

(import_block
  "import" @keyword.import)

((identifier) @namespace
  (#match? @namespace "^(spl|df)$"))

; Keywords
"df" @keyword.function
"if" @keyword.control
"else" @keyword.control
"for" @keyword.repeat
"in" @keyword.repeat
"while" @keyword.repeat
"return" @keyword.return
"import" @keyword.control.import
"to" @keyword.control.import

; Functions
(function_definition
  name: (identifier) @function)

(call_expression
  function: (identifier) @function.call)

; Built-in df.* widgets
(member_expression
  object: "df"
  property: (property_identifier) @type.builtin)

; Built-in modules
((identifier) @module.builtin
  (#match? @module.builtin "^(math|str|list|fs|time|sys)$"))

; Properties
(member_expression
  property: (property_identifier) @property)

; Literals
(string) @string
(escape_sequence) @string.escape
(integer) @number
(float) @number.float
(boolean) @boolean
(null) @constant.builtin

(identifier) @variable

; Operators
[
  "+"
  "-"
  "*"
  "/"
  "%"
  "=="
  "!="
  "<"
  ">"
  "<="
  ">="
  "&&"
  "||"
  "!"
  "="
  "+="
  "-="
  "->"
] @operator

; Punctuation
[
  "("
  ")"
  "["
  "]"
  "{"
  "}"
] @punctuation.bracket

[
  ","
  "."
  ":"
] @punctuation.delimiter
