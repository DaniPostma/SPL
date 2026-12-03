#ifndef SPL_LEXER_H
#define SPL_LEXER_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TOK_EOF = 0,
    TOK_ERROR,
    TOK_NEWLINE,

    /* Identifiers & Keywords */
    TOK_IDENT,
    TOK_DF,
    TOK_IF,
    TOK_ELSE,
    TOK_WHILE,
    TOK_FOR,
    TOK_IN,
    TOK_RETURN,
    TOK_IMPORT,
    TOK_TO,
    TOK_TRUE,
    TOK_FALSE,
    TOK_NULL,

    /* Literals */
    TOK_INT,
    TOK_FLOAT,
    TOK_STRING,

    /* Operators */
    TOK_PLUS,       /* + */
    TOK_MINUS,      /* - */
    TOK_STAR,       /* * */
    TOK_SLASH,      /* / */
    TOK_PERCENT,    /* % */
    TOK_EQ_EQ,      /* == */
    TOK_BANG_EQ,    /* != */
    TOK_LT,         /* < */
    TOK_LT_EQ,      /* <= */
    TOK_GT,         /* > */
    TOK_GT_EQ,      /* >= */
    TOK_AMP_AMP,    /* && */
    TOK_PIPE_PIPE,  /* || */
    TOK_BANG,       /* ! */
    TOK_EQ,         /* = */
    TOK_PLUS_EQ,    /* += */
    TOK_MINUS_EQ,   /* -= */
    TOK_ARROW,      /* -> */

    /* Punctuation */
    TOK_DOT,        /* . */
    TOK_COMMA,      /* , */
    TOK_COLON,      /* : */
    TOK_SEMICOLON,  /* ; */
    TOK_LPAREN,     /* ( */
    TOK_RPAREN,     /* ) */
    TOK_LBRACE,     /* { */
    TOK_RBRACE,     /* } */
    TOK_LBRACKET,   /* [ */
    TOK_RBRACKET    /* ] */
} SplTokenType;

typedef struct {
    SplTokenType type;
    const char *start;
    size_t length;
    size_t line;
    size_t column;
} SplToken;

typedef struct {
    const char *source;
    size_t length;
    size_t pos;
    size_t line;
    size_t column;
} SplLexer;

/* Initialize a lexer over a source buffer (need not be NUL-terminated). */
void spl_lexer_init(SplLexer *lexer, const char *source, size_t length);

/* Return the next token from the source buffer. */
SplToken spl_lexer_next(SplLexer *lexer);

/* Return a human-readable name for a token type. */
const char *spl_token_type_name(SplTokenType type);

#ifdef __cplusplus
}
#endif

#endif /* SPL_LEXER_H */
