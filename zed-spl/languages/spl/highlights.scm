; Keywords & definitions
(function_definition
  "df" @keyword.function
  name: (identifier) @function)

"df" @keyword.function

(return_statement "return" @keyword.return)
(if_statement ["if" "else" "elif"] @keyword.control)
(loop_statement ["for" "while" "in"] @keyword.repeat)

; Comments: ##(...) and #
(comment) @comment
(block_comment) @comment.block

((comment) @comment.doc
  (#match? @comment.doc "^##\\("))

; Strings
(string) @string
(escape_sequence) @string.escape

; Numbers
(number) @number
(integer) @number
(float) @number.float

; Booleans & null
(boolean) @boolean
(null) @constant.builtin

; GUI widgets
((identifier) @type.builtin
  (#match? @type.builtin "^(Window|Button|Label|TextBox|Input|Panel|Canvas|Grid|List|Menu|Dialog|Slider|Checkbox)$"))

(widget_expression
  type: (identifier) @type.builtin)

; Functions & calls
(call_expression
  function: (identifier) @function.call)

; Identifiers & properties
(property_identifier) @property
(identifier) @variable

; Operators & punctuation
[
  "+"
  "-"
  "*"
  "/"
  "%"
  "="
  "=="
  "!="
  "<"
  ">"
  "<="
  ">="
  "&&"
  "||"
  "!"
] @operator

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
  ";"
] @punctuation.delimiter
