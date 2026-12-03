/**
 * Tree-sitter grammar for SPL (Simple Programming Language).
 *
 * Mirrors the constructs accepted by the reference parser in src/parser.c so
 * that `.spl` files highlight, outline, and bracket correctly in Zed.
 */

module.exports = grammar({
  name: 'spl',

  extras: $ => [
    /\s+/,
    $.comment,
    $.block_comment,
  ],

  word: $ => $.identifier,

  conflicts: $ => [
    [$.parameters, $._primary],
    [$.function_definition, $._primary],
    [$.block, $.map],
    [$.return_statement],
  ],

  rules: {
    source_file: $ => repeat($.statement),

    statement: $ => choice(
      $.package_declaration,
      $.function_definition,
      $.if_statement,
      $.for_statement,
      $.while_statement,
      $.return_statement,
      $.import_statement,
      $.block,
      $.expression_statement,
    ),

    package_declaration: $ => seq(
      'package',
      '=',
      '(',
      field('name', $.string),
      ')',
    ),

    expression_statement: $ => $.expression,

    function_definition: $ => seq(
      'df',
      field('name', $.identifier),
      field('parameters', $.parameters),
      field('body', $.block),
    ),

    if_statement: $ => prec.right(seq(
      'if',
      field('condition', $.expression),
      field('consequence', $.block),
      optional(seq('else', choice($.if_statement, $.block))),
    )),

    for_statement: $ => seq(
      'for',
      field('variable', $.identifier),
      'in',
      field('iterable', $.expression),
      field('body', $.block),
    ),

    while_statement: $ => seq(
      'while',
      field('condition', $.expression),
      field('body', $.block),
    ),

    return_statement: $ => seq('return', optional($.expression)),

    import_statement: $ => prec.right(seq(
      'import',
      field('library', $.dotted_name),
      'to',
      field('package', $.dotted_name),
      ',',
      field('file', $.dotted_name),
      optional($.import_block),
    )),

    import_block: $ => seq(
      '{',
      $.dotted_name,
      '{',
      'import',
      '}',
      '}',
    ),

    dotted_name: $ => seq(
      $.identifier,
      repeat(seq('.', $.identifier)),
    ),

    block: $ => seq('{', repeat($.statement), '}'),

    parameters: $ => seq(
      '(',
      optional(seq($.identifier, repeat(seq(',', $.identifier)))),
      ')',
    ),

    expression: $ => choice($.assignment_expression, $._or),

    assignment_expression: $ => prec.right(7, seq(
      field('left', $._postfix),
      field('operator', choice('=', '+=', '-=')),
      field('right', $.expression),
    )),

    _or: $ => choice($._and, prec.left(1, seq($._or, '||', $._and))),
    _and: $ => choice($._equality, prec.left(2, seq($._and, '&&', $._equality))),
    _equality: $ => choice($._comparison, prec.left(3, seq($._equality, choice('==', '!='), $._comparison))),
    _comparison: $ => choice($._term, prec.left(4, seq($._comparison, choice('<', '<=', '>', '>='), $._term))),
    _term: $ => choice($._factor, prec.left(5, seq($._term, choice('+', '-'), $._factor))),
    _factor: $ => choice($._unary, prec.left(6, seq($._factor, choice('*', '/', '%'), $._unary))),

    _unary: $ => choice($._postfix, $.unary_expression),
    unary_expression: $ => prec(7, seq(choice('-', '!'), $._unary)),

    _postfix: $ => choice(
      $._primary,
      $.call_expression,
      $.member_expression,
      $.index_expression,
    ),

    call_expression: $ => prec(10, seq(
      field('function', $._postfix),
      field('arguments', $.arguments),
    )),

    member_expression: $ => prec(10, seq(
      field('object', $._postfix),
      '.',
      field('property', $.property_identifier),
    )),

    index_expression: $ => prec(10, seq(
      field('object', $._postfix),
      '[',
      field('index', $.expression),
      ']',
    )),

    arguments: $ => seq(
      '(',
      optional(seq($.expression, repeat(seq(',', $.expression)))),
      ')',
    ),

    _primary: $ => choice(
      $.identifier,
      'df',
      $.integer,
      $.float,
      $.string,
      $.boolean,
      $.null,
      $.array,
      $.map,
      $.parenthesized_expression,
      $.lambda,
    ),

    array: $ => seq(
      '[',
      optional(seq($.expression, repeat(seq(',', $.expression)))),
      ']',
    ),

    map: $ => seq(
      '{',
      optional(seq($.map_entry, repeat(seq(',', $.map_entry)))),
      '}',
    ),

    map_entry: $ => seq(
      field('key', choice($.identifier, $.string)),
      ':',
      field('value', $.expression),
    ),

    parenthesized_expression: $ => seq('(', $.expression, ')'),

    lambda: $ => prec(1, choice(
      seq('->', $.block),
      seq($.parameters, '->', $.block),
    )),

    identifier: $ => /[a-zA-Z_][a-zA-Z0-9_]*/,
    property_identifier: $ => alias($.identifier, $.property_identifier),

    comment: $ => token(prec(-1, seq('#', /[^\n]*/))),
    block_comment: $ => token(prec(1, /##\(([^()]|\([^()]*\))*\)/)),

    string: $ => choice(
      seq('"', repeat(choice($.escape_sequence, /[^"\\]+/)), '"'),
      seq("'", repeat(choice($.escape_sequence, /[^'\\]+/)), "'"),
    ),

    escape_sequence: $ => token(seq('\\', /./)),

    float: $ => token(choice(
      /[0-9]+\.[0-9]+([eE][+-]?[0-9]+)?/,
      /[0-9]+[eE][+-]?[0-9]+/,
    )),

    integer: $ => token(/[0-9]+/),

    boolean: $ => choice('true', 'false'),
    null: $ => 'null',
  },
});
