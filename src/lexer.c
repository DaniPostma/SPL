#include "lexer.h"

#include <stdbool.h>
#include <string.h>

static inline bool is_at_end(const SplLexer *lexer) {
    return lexer->pos >= lexer->length;
}

static inline char peek(const SplLexer *lexer) {
    if (is_at_end(lexer)) {
        return '\0';
    }
    return lexer->source[lexer->pos];
}

static inline char peek_next(const SplLexer *lexer) {
    if (lexer->pos + 1 >= lexer->length) {
        return '\0';
    }
    return lexer->source[lexer->pos + 1];
}

static inline char advance(SplLexer *lexer) {
    char c = lexer->source[lexer->pos++];
    if (c == '\n') {
        lexer->line++;
        lexer->column = 1;
    } else {
        lexer->column++;
    }
    return c;
}

static inline bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

static inline bool is_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static inline bool is_alnum(char c) {
    return is_alpha(c) || is_digit(c);
}

static SplToken make_token(SplTokenType type, const char *start, size_t length,
                           size_t line, size_t column) {
    SplToken tok;
    tok.type = type;
    tok.start = start;
    tok.length = length;
    tok.line = line;
    tok.column = column;
    return tok;
}

static SplToken error_token(const char *message, size_t line, size_t column) {
    return make_token(TOK_ERROR, message, strlen(message), line, column);
}

/* Skip horizontal whitespace and comments. Returns false if an unterminated
   block comment is encountered, setting *err_tok. */
static bool skip_whitespace_and_comments(SplLexer *lexer, SplToken *err_tok) {
    for (;;) {
        if (is_at_end(lexer)) {
            return true;
        }
        char c = peek(lexer);
        if (c == ' ' || c == '\t') {
            advance(lexer);
        } else if (c == '\r' && peek_next(lexer) != '\n') {
            advance(lexer);
        } else if (c == '#') {
            if (peek_next(lexer) == '#' && lexer->pos + 2 < lexer->length &&
                lexer->source[lexer->pos + 2] == '(') {
                /* Multi-line / inline comment: ##(...) with nested parens */
                size_t start_line = lexer->line;
                size_t start_col = lexer->column;
                advance(lexer); /* # */
                advance(lexer); /* # */
                advance(lexer); /* ( */
                int depth = 1;
                while (depth > 0 && !is_at_end(lexer)) {
                    char ch = advance(lexer);
                    if (ch == '(') {
                        depth++;
                    } else if (ch == ')') {
                        depth--;
                    }
                }
                if (depth > 0) {
                    *err_tok = error_token("Unterminated ##(...) comment",
                                           start_line, start_col);
                    return false;
                }
            } else {
                /* Single-line comment (# ... or #!/usr/bin/env spl) */
                while (!is_at_end(lexer) && peek(lexer) != '\n' &&
                       !(peek(lexer) == '\r' && peek_next(lexer) == '\n')) {
                    advance(lexer);
                }
            }
        } else {
            return true;
        }
    }
}

static SplTokenType check_keyword(const char *start, size_t length) {
    switch (length) {
        case 2:
            if (memcmp(start, "df", 2) == 0) return TOK_DF;
            if (memcmp(start, "if", 2) == 0) return TOK_IF;
            if (memcmp(start, "in", 2) == 0) return TOK_IN;
            if (memcmp(start, "to", 2) == 0) return TOK_TO;
            break;
        case 3:
            if (memcmp(start, "for", 3) == 0) return TOK_FOR;
            break;
        case 4:
            if (memcmp(start, "else", 4) == 0) return TOK_ELSE;
            if (memcmp(start, "true", 4) == 0) return TOK_TRUE;
            if (memcmp(start, "null", 4) == 0) return TOK_NULL;
            break;
        case 5:
            if (memcmp(start, "while", 5) == 0) return TOK_WHILE;
            if (memcmp(start, "false", 5) == 0) return TOK_FALSE;
            break;
        case 6:
            if (memcmp(start, "return", 6) == 0) return TOK_RETURN;
            if (memcmp(start, "import", 6) == 0) return TOK_IMPORT;
            break;
        default:
            break;
    }
    return TOK_IDENT;
}

static SplToken lex_identifier(SplLexer *lexer) {
    const char *start = lexer->source + lexer->pos;
    size_t start_pos = lexer->pos;
    size_t line = lexer->line;
    size_t col = lexer->column;

    while (!is_at_end(lexer) && is_alnum(peek(lexer))) {
        advance(lexer);
    }

    size_t length = lexer->pos - start_pos;
    SplTokenType type = check_keyword(start, length);
    return make_token(type, start, length, line, col);
}

static SplToken lex_number(SplLexer *lexer) {
    const char *start = lexer->source + lexer->pos;
    size_t start_pos = lexer->pos;
    size_t line = lexer->line;
    size_t col = lexer->column;
    bool is_float = false;

    while (!is_at_end(lexer) && is_digit(peek(lexer))) {
        advance(lexer);
    }

    if (peek(lexer) == '.' && is_digit(peek_next(lexer))) {
        is_float = true;
        advance(lexer); /* . */
        while (!is_at_end(lexer) && is_digit(peek(lexer))) {
            advance(lexer);
        }
    }

    if (peek(lexer) == 'e' || peek(lexer) == 'E') {
        char next = peek_next(lexer);
        bool has_exp = is_digit(next) ||
                       ((next == '+' || next == '-') &&
                        lexer->pos + 2 < lexer->length &&
                        is_digit(lexer->source[lexer->pos + 2]));
        if (has_exp) {
            is_float = true;
            advance(lexer); /* e/E */
            if (peek(lexer) == '+' || peek(lexer) == '-') {
                advance(lexer);
            }
            while (!is_at_end(lexer) && is_digit(peek(lexer))) {
                advance(lexer);
            }
        }
    }

    return make_token(is_float ? TOK_FLOAT : TOK_INT, start,
                      lexer->pos - start_pos, line, col);
}

static SplToken lex_string(SplLexer *lexer, char quote) {
    const char *start = lexer->source + lexer->pos;
    size_t start_pos = lexer->pos;
    size_t line = lexer->line;
    size_t col = lexer->column;

    advance(lexer); /* opening quote */

    while (!is_at_end(lexer)) {
        char c = advance(lexer);
        if (c == quote) {
            return make_token(TOK_STRING, start, lexer->pos - start_pos, line, col);
        }
        if (c == '\\') {
            if (is_at_end(lexer)) {
                break;
            }
            advance(lexer); /* escaped char */
        }
    }

    return error_token("Unterminated string literal", line, col);
}

void spl_lexer_init(SplLexer *lexer, const char *source, size_t length) {
    lexer->source = source;
    lexer->length = length;
    lexer->pos = 0;
    lexer->line = 1;
    lexer->column = 1;
}

SplToken spl_lexer_next(SplLexer *lexer) {
    SplToken err_tok;
    if (!skip_whitespace_and_comments(lexer, &err_tok)) {
        return err_tok;
    }

    if (is_at_end(lexer)) {
        return make_token(TOK_EOF, lexer->source + lexer->pos, 0,
                          lexer->line, lexer->column);
    }

    const char *start = lexer->source + lexer->pos;
    size_t line = lexer->line;
    size_t col = lexer->column;
    char c = peek(lexer);

    /* Newlines */
    if (c == '\r' && peek_next(lexer) == '\n') {
        advance(lexer);
        advance(lexer);
        return make_token(TOK_NEWLINE, start, 2, line, col);
    }
    if (c == '\n') {
        advance(lexer);
        return make_token(TOK_NEWLINE, start, 1, line, col);
    }

    /* Identifiers and keywords */
    if (is_alpha(c)) {
        return lex_identifier(lexer);
    }

    /* Numbers */
    if (is_digit(c)) {
        return lex_number(lexer);
    }

    /* Strings */
    if (c == '"' || c == '\'') {
        return lex_string(lexer, c);
    }

    /* Operators & Punctuation */
    advance(lexer);
    switch (c) {
        case '+':
            if (peek(lexer) == '=') {
                advance(lexer);
                return make_token(TOK_PLUS_EQ, start, 2, line, col);
            }
            return make_token(TOK_PLUS, start, 1, line, col);
        case '-':
            if (peek(lexer) == '=') {
                advance(lexer);
                return make_token(TOK_MINUS_EQ, start, 2, line, col);
            }
            if (peek(lexer) == '>') {
                advance(lexer);
                return make_token(TOK_ARROW, start, 2, line, col);
            }
            return make_token(TOK_MINUS, start, 1, line, col);
        case '*':
            return make_token(TOK_STAR, start, 1, line, col);
        case '/':
            return make_token(TOK_SLASH, start, 1, line, col);
        case '%':
            return make_token(TOK_PERCENT, start, 1, line, col);
        case '=':
            if (peek(lexer) == '=') {
                advance(lexer);
                return make_token(TOK_EQ_EQ, start, 2, line, col);
            }
            return make_token(TOK_EQ, start, 1, line, col);
        case '!':
            if (peek(lexer) == '=') {
                advance(lexer);
                return make_token(TOK_BANG_EQ, start, 2, line, col);
            }
            return make_token(TOK_BANG, start, 1, line, col);
        case '<':
            if (peek(lexer) == '=') {
                advance(lexer);
                return make_token(TOK_LT_EQ, start, 2, line, col);
            }
            return make_token(TOK_LT, start, 1, line, col);
        case '>':
            if (peek(lexer) == '=') {
                advance(lexer);
                return make_token(TOK_GT_EQ, start, 2, line, col);
            }
            return make_token(TOK_GT, start, 1, line, col);
        case '&':
            if (peek(lexer) == '&') {
                advance(lexer);
                return make_token(TOK_AMP_AMP, start, 2, line, col);
            }
            return error_token("Unexpected character '&'", line, col);
        case '|':
            if (peek(lexer) == '|') {
                advance(lexer);
                return make_token(TOK_PIPE_PIPE, start, 2, line, col);
            }
            return error_token("Unexpected character '|'", line, col);
        case '.':
            return make_token(TOK_DOT, start, 1, line, col);
        case ',':
            return make_token(TOK_COMMA, start, 1, line, col);
        case ':':
            return make_token(TOK_COLON, start, 1, line, col);
        case ';':
            return make_token(TOK_SEMICOLON, start, 1, line, col);
        case '(':
            return make_token(TOK_LPAREN, start, 1, line, col);
        case ')':
            return make_token(TOK_RPAREN, start, 1, line, col);
        case '{':
            return make_token(TOK_LBRACE, start, 1, line, col);
        case '}':
            return make_token(TOK_RBRACE, start, 1, line, col);
        case '[':
            return make_token(TOK_LBRACKET, start, 1, line, col);
        case ']':
            return make_token(TOK_RBRACKET, start, 1, line, col);
        default:
            return error_token("Unexpected character", line, col);
    }
}

const char *spl_token_type_name(SplTokenType type) {
    switch (type) {
        case TOK_EOF:       return "EOF";
        case TOK_ERROR:     return "ERROR";
        case TOK_NEWLINE:   return "NEWLINE";
        case TOK_IDENT:     return "IDENT";
        case TOK_DF:        return "DF";
        case TOK_IF:        return "IF";
        case TOK_ELSE:      return "ELSE";
        case TOK_WHILE:     return "WHILE";
        case TOK_FOR:       return "FOR";
        case TOK_IN:        return "IN";
        case TOK_RETURN:    return "RETURN";
        case TOK_IMPORT:    return "IMPORT";
        case TOK_TO:        return "TO";
        case TOK_TRUE:      return "TRUE";
        case TOK_FALSE:     return "FALSE";
        case TOK_NULL:      return "NULL";
        case TOK_INT:       return "INT";
        case TOK_FLOAT:     return "FLOAT";
        case TOK_STRING:    return "STRING";
        case TOK_PLUS:      return "PLUS";
        case TOK_MINUS:     return "MINUS";
        case TOK_STAR:      return "STAR";
        case TOK_SLASH:     return "SLASH";
        case TOK_PERCENT:   return "PERCENT";
        case TOK_EQ_EQ:     return "EQ_EQ";
        case TOK_BANG_EQ:   return "BANG_EQ";
        case TOK_LT:        return "LT";
        case TOK_LT_EQ:     return "LT_EQ";
        case TOK_GT:        return "GT";
        case TOK_GT_EQ:     return "GT_EQ";
        case TOK_AMP_AMP:   return "AMP_AMP";
        case TOK_PIPE_PIPE: return "PIPE_PIPE";
        case TOK_BANG:      return "BANG";
        case TOK_EQ:        return "EQ";
        case TOK_PLUS_EQ:   return "PLUS_EQ";
        case TOK_MINUS_EQ:  return "MINUS_EQ";
        case TOK_ARROW:     return "ARROW";
        case TOK_DOT:       return "DOT";
        case TOK_COMMA:     return "COMMA";
        case TOK_COLON:     return "COLON";
        case TOK_SEMICOLON: return "SEMICOLON";
        case TOK_LPAREN:    return "LPAREN";
        case TOK_RPAREN:    return "RPAREN";
        case TOK_LBRACE:    return "LBRACE";
        case TOK_RBRACE:    return "RBRACE";
        case TOK_LBRACKET:  return "LBRACKET";
        case TOK_RBRACKET:  return "RBRACKET";
        default:            return "UNKNOWN";
    }
}
