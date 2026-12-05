/* lexer.c — pure C11 tokenizer for SPL.
 * Supports: shebang skip, # single-line comments, ##( ... ) nested comments.
 */
#include "spl.h"

Lexer *lex_new(const char *src) {
    Lexer *lx = xmalloc(sizeof(Lexer));
    lx->toks = NULL; lx->n = lx->cap = 0;
    lx->src = src; lx->pos = 0; lx->line = 1;
    return lx;
}

static void lex_push(Lexer *lx, TokType t, const char *text, double num, int line) {
    if (lx->n == lx->cap) { lx->cap = lx->cap ? lx->cap * 2 : 64; lx->toks = xrealloc(lx->toks, lx->cap * sizeof(Token)); }
    lx->toks[lx->n].type = t;
    lx->toks[lx->n].text = text ? xstrdup(text) : NULL;
    lx->toks[lx->n].num = num;
    lx->toks[lx->n].line = line;
    lx->n++;
}

static void skip_comments(Lexer *lx) {
    const char *s = lx->src;
    for (;;) {
        if (s[lx->pos] == '#') {
            /* ##( ... ) nested block comment */
            if (s[lx->pos + 1] == '#' && s[lx->pos + 2] == '(') {
                int depth = 1;
                lx->pos += 3;
                while (s[lx->pos] && depth > 0) {
                    if (s[lx->pos] == '#' && s[lx->pos + 1] == '(') { depth++; lx->pos += 2; }
                    else if (s[lx->pos] == ')' && s[lx->pos - 1] == '#' && s[lx->pos - 2] == '#') { depth--; lx->pos++; }
                    else if (s[lx->pos] == ')') { depth--; lx->pos++; }
                    else { if (s[lx->pos] == '\n') lx->line++; lx->pos++; }
                }
                continue;
            }
            /* # single-line comment */
            while (s[lx->pos] && s[lx->pos] != '\n') lx->pos++;
            continue;
        }
        if (s[lx->pos] == '\n') { lx->line++; lx->pos++; continue; }
        if (isspace((unsigned char)s[lx->pos])) { lx->pos++; continue; }
        break;
    }
}

static int isident0(int c) { return isalpha(c) || c == '_'; }
static int isidentc(int c) { return isalnum(c) || c == '_'; }

Token *lex_all(Lexer *lx) {
    const char *s = lx->src;
    /* shebang skip */
    if (s[0] == '#' && s[1] == '!') {
        while (s[lx->pos] && s[lx->pos] != '\n') lx->pos++;
        /* lex_all's comment skipper handles the rest */
    }
    for (;;) {
        skip_comments(lx);
        int line = lx->line;
        char c = s[lx->pos];
        if (!c) break;

        if (isdigit((unsigned char)c) || (c == '.' && isdigit((unsigned char)s[lx->pos + 1]))) {
            char buf[128]; int i = 0;
            while (i < 127 && (isdigit((unsigned char)c) || c == '.')) { buf[i++] = c; lx->pos++; c = s[lx->pos]; }
            buf[i] = 0;
            lex_push(lx, T_NUMBER, buf, atof(buf), line);
            continue;
        }
        if (c == '"' || c == '\'') {
            char quote = c; lx->pos++;
            size_t cap = 32, len = 0; char *buf = xmalloc(cap);
            while (s[lx->pos] && s[lx->pos] != quote) {
                char ch = s[lx->pos];
                if (ch == '\\' && s[lx->pos + 1]) {
                    lx->pos++;
                    char e = s[lx->pos];
                    ch = e == 'n' ? '\n' : e == 't' ? '\t' : e == '\\' ? '\\' : e == '"' ? '"' : e == '\'' ? '\'' : e;
                }
                if (len + 4 >= cap) { cap *= 2; buf = xrealloc(buf, cap); }
                buf[len++] = ch;
                lx->pos++;
            }
            buf[len] = 0;
            lx->pos++; /* closing quote */
            lex_push(lx, T_STRING, buf, 0, line);
            free(buf);
            continue;
        }
        if (isident0(c)) {
            char buf[256]; int i = 0;
            while (i < 255 && isidentc(s[lx->pos])) buf[i++] = s[lx->pos++];
            buf[i] = 0;
            TokType t = T_IDENT;
            if (!strcmp(buf, "df")) {
                /* 'df' is the function keyword, but df.* is the GUI namespace:
                 * treat as identifier when followed (after spaces) by '.' */
                size_t look = lx->pos;
                while (look < strlen(s) && (s[look] == ' ' || s[look] == '\t')) look++;
                if (s[look] == '.') t = T_IDENT; else t = T_KW_DF;
            }
            else if      (!strcmp(buf, "if"))     t = T_KW_IF;
            else if (!strcmp(buf, "else"))   t = T_KW_ELSE;
            else if (!strcmp(buf, "while"))  t = T_KW_WHILE;
            else if (!strcmp(buf, "for"))    t = T_KW_FOR;
            else if (!strcmp(buf, "in"))     t = T_KW_IN;
            else if (!strcmp(buf, "return")) t = T_KW_RETURN;
            else if (!strcmp(buf, "true"))   t = T_KW_TRUE;
            else if (!strcmp(buf, "false"))  t = T_KW_FALSE;
            else if (!strcmp(buf, "null"))   t = T_KW_NULL;
            else if (!strcmp(buf, "import")) t = T_KW_IMPORT;
            else if (!strcmp(buf, "to"))     t = T_KW_TO;
            lex_push(lx, t, buf, 0, line);
            continue;
        }
        lx->pos++;
        switch (c) {
        case '(': lex_push(lx, T_LPAREN, "(", 0, line); break;
        case ')': lex_push(lx, T_RPAREN, ")", 0, line); break;
        case '{': lex_push(lx, T_LBRACE, "{", 0, line); break;
        case '}': lex_push(lx, T_RBRACE, "}", 0, line); break;
        case '[': lex_push(lx, T_LBRACKET, "[", 0, line); break;
        case ']': lex_push(lx, T_RBRACKET, "]", 0, line); break;
        case ',': lex_push(lx, T_COMMA, ",", 0, line); break;
        case ':': lex_push(lx, T_COLON, ":", 0, line); break;
        case '.': lex_push(lx, T_DOT, ".", 0, line); break;
        case '+':
            if (s[lx->pos] == '=') { lx->pos++; lex_push(lx, T_PLUSEQ, "+=", 0, line); }
            else lex_push(lx, T_PLUS, "+", 0, line);
            break;
        case '*': lex_push(lx, T_STAR, "*", 0, line); break;
        case '/': lex_push(lx, T_SLASH, "/", 0, line); break;
        case '%': lex_push(lx, T_PERCENT, "%", 0, line); break;
        case '-':
            if (s[lx->pos] == '>') { lx->pos++; lex_push(lx, T_ARROW, "->", 0, line); }
            else if (s[lx->pos] == '=') { lx->pos++; lex_push(lx, T_MINUSEQ, "-=", 0, line); }
            else lex_push(lx, T_MINUS, "-", 0, line);
            break;
        case '=':
            if (s[lx->pos] == '=') { lx->pos++; lex_push(lx, T_EQEQ, "==", 0, line); }
            else lex_push(lx, T_EQ, "=", 0, line);
            break;
        case '!':
            if (s[lx->pos] == '=') { lx->pos++; lex_push(lx, T_NEQ, "!=", 0, line); }
            else lex_push(lx, T_NOT, "!", 0, line);
            break;
        case '<':
            if (s[lx->pos] == '=') { lx->pos++; lex_push(lx, T_LE, "<=", 0, line); }
            else lex_push(lx, T_LT, "<", 0, line);
            break;
        case '>':
            if (s[lx->pos] == '=') { lx->pos++; lex_push(lx, T_GE, ">=", 0, line); }
            else lex_push(lx, T_GT, ">", 0, line);
            break;
        case '&':
            if (s[lx->pos] == '&') { lx->pos++; lex_push(lx, T_AND, "&&", 0, line); }
            else lex_push(lx, T_EOF, NULL, 0, line); /* single & invalid: skip */
            break;
        case '|':
            if (s[lx->pos] == '|') { lx->pos++; lex_push(lx, T_OR, "||", 0, line); }
            else lex_push(lx, T_EOF, NULL, 0, line);
            break;
        default: break; /* skip unknown char */
        }
    }
    lex_push(lx, T_EOF, NULL, 0, lx->line);
    return lx->toks;
}
