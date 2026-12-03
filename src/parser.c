#define _POSIX_C_SOURCE 200809L
#include "parser.h"
#include "lexer.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Memory & List Helpers ---- */

static char *spl_strndup(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static SplAstNode *ast_new(SplAstKind kind, int line, int col) {
    SplAstNode *n = (SplAstNode *)calloc(1, sizeof(SplAstNode));
    if (!n) return NULL;
    n->kind = kind;
    n->line = line;
    n->col = col;
    return n;
}

static void str_list_push(SplStrList *list, char *s) {
    if (list->count >= list->capacity) {
        size_t cap = list->capacity ? list->capacity * 2 : 4;
        char **items = (char **)realloc(list->items, cap * sizeof(char *));
        if (!items) return;
        list->items = items;
        list->capacity = cap;
    }
    list->items[list->count++] = s;
}

static void node_list_push(SplNodeList *list, SplAstNode *n) {
    if (list->count >= list->capacity) {
        size_t cap = list->capacity ? list->capacity * 2 : 8;
        SplAstNode **items = (SplAstNode **)realloc(list->items, cap * sizeof(SplAstNode *));
        if (!items) return;
        list->items = items;
        list->capacity = cap;
    }
    list->items[list->count++] = n;
}

static void map_entries_push(SplMapEntries *m, SplAstNode *k, SplAstNode *v) {
    if (m->count >= m->capacity) {
        size_t cap = m->capacity ? m->capacity * 2 : 4;
        SplAstNode **keys = (SplAstNode **)realloc(m->keys, cap * sizeof(SplAstNode *));
        SplAstNode **vals = (SplAstNode **)realloc(m->values, cap * sizeof(SplAstNode *));
        if (!keys || !vals) return;
        m->keys = keys;
        m->values = vals;
        m->capacity = cap;
    }
    m->keys[m->count] = k;
    m->values[m->count] = v;
    m->count++;
}

static void str_list_free(SplStrList *list) {
    for (size_t i = 0; i < list->count; i++) {
        free(list->items[i]);
    }
    free(list->items);
}

static void node_list_free(SplNodeList *list) {
    for (size_t i = 0; i < list->count; i++) {
        spl_ast_free(list->items[i]);
    }
    free(list->items);
}

void spl_ast_free(SplAstNode *node) {
    if (!node) return;
    switch (node->kind) {
        case AST_INT:
        case AST_FLOAT:
        case AST_BOOL:
        case AST_NULL:
            break;
        case AST_STRING:
            free(node->as.str_val.data);
            break;
        case AST_IDENT:
            free(node->as.ident);
            break;
        case AST_ARRAY:
        case AST_BLOCK:
        case AST_PROGRAM:
            node_list_free(&node->as.list);
            break;
        case AST_MAP:
            for (size_t i = 0; i < node->as.map.count; i++) {
                spl_ast_free(node->as.map.keys[i]);
                spl_ast_free(node->as.map.values[i]);
            }
            free(node->as.map.keys);
            free(node->as.map.values);
            break;
        case AST_LAMBDA:
            str_list_free(&node->as.lambda.params);
            spl_ast_free(node->as.lambda.body);
            break;
        case AST_UNARY:
            spl_ast_free(node->as.unary.operand);
            break;
        case AST_BINARY:
            spl_ast_free(node->as.binary.left);
            spl_ast_free(node->as.binary.right);
            break;
        case AST_CALL:
            spl_ast_free(node->as.call.callee);
            node_list_free(&node->as.call.args);
            break;
        case AST_MEMBER:
            spl_ast_free(node->as.member.object);
            free(node->as.member.property);
            break;
        case AST_INDEX:
            spl_ast_free(node->as.index.object);
            spl_ast_free(node->as.index.index);
            break;
        case AST_ASSIGN:
            spl_ast_free(node->as.assign.target);
            spl_ast_free(node->as.assign.value);
            break;
        case AST_EXPR_STMT:
            spl_ast_free(node->as.expr_stmt.expr);
            break;
        case AST_VAR_DECL:
            free(node->as.ident);
            break;
        case AST_FN_DECL:
            free(node->as.fn_decl.name);
            str_list_free(&node->as.fn_decl.params);
            spl_ast_free(node->as.fn_decl.body);
            break;
        case AST_IF:
            spl_ast_free(node->as.if_stmt.cond);
            spl_ast_free(node->as.if_stmt.then_branch);
            spl_ast_free(node->as.if_stmt.else_branch);
            break;
        case AST_WHILE:
            spl_ast_free(node->as.while_stmt.cond);
            spl_ast_free(node->as.while_stmt.body);
            break;
        case AST_FOR:
            free(node->as.for_stmt.var_name);
            spl_ast_free(node->as.for_stmt.iterable);
            spl_ast_free(node->as.for_stmt.body);
            break;
        case AST_RETURN:
            spl_ast_free(node->as.ret.value);
            break;
        case AST_IMPORT:
            free(node->as.import_stmt.lib_name);
            free(node->as.import_stmt.target_pkg);
            free(node->as.import_stmt.target_file);
            break;
        case AST_ASSERT:
            spl_ast_free(node->as.assert_stmt.cond);
            break;
    }
    free(node);
}

/* ---- Parser State ---- */

typedef struct {
    SplLexer lexer;
    const char *filename;
    SplToken current;
    SplToken next;
    bool has_next;
    bool had_error;
    int error_line;
    int error_col;
    char error_msg[512];
} Parser;

static void parser_error(Parser *p, const SplToken *tok, const char *msg) {
    if (p->had_error) return;
    p->had_error = true;
    p->error_line = (int)tok->line;
    p->error_col = (int)tok->column;

    /* Extract the offending source line */
    const char *src = p->lexer.source;
    size_t len = p->lexer.length;
    size_t cur_line = 1;
    size_t line_start = 0;
    for (size_t i = 0; i < len && cur_line < tok->line; i++) {
        if (src[i] == '\n') {
            cur_line++;
            line_start = i + 1;
        }
    }
    size_t line_end = line_start;
    while (line_end < len && src[line_end] != '\n' && src[line_end] != '\r') {
        line_end++;
    }
    size_t line_len = line_end - line_start;
    if (line_len > 120) line_len = 120;

    char line_buf[128];
    memcpy(line_buf, src + line_start, line_len);
    line_buf[line_len] = '\0';

    char caret_pad[128];
    size_t pad = (tok->column > 1) ? tok->column - 1 : 0;
    if (pad > 120) pad = 120;
    memset(caret_pad, ' ', pad);
    caret_pad[pad] = '\0';

    const char *help = "check syntax near the highlighted token";
    if (strstr(msg, "')'")) help = "add a matching ')' to close the parenthesized expression or call";
    else if (strstr(msg, "'}}'")) help = "add '}}' to close the double-brace scoped block";
    else if (strstr(msg, "'}'")) help = "add a matching '}' to close the block or map literal";
    else if (strstr(msg, "']]'")) help = "add ']]' to close the double-bracket guard expression";
    else if (strstr(msg, "']'")) help = "add a matching ']' to close the array or index expression";
    else if (strstr(msg, "'to'")) help = "use: import spl.<lib> to <package>, <filename>\\n{spl.<lib> {\\nimport}";
    else if (strstr(msg, "'import'")) help = "inside the import block, write: {spl.<lib> { import }";
    else if (strstr(msg, "'{'")) help = "open a block with '{' (or '{{ ... }}' for a scoped block)";
    else if (strstr(msg, "'('")) help = "open parameters or arguments with '('";
    else if (strstr(msg, "':'")) help = "separate map keys and values with ':' (e.g. {key: value})";
    else if (strstr(msg, "','")) help = "separate items with ','";
    else if (strstr(msg, "'in'")) help = "use 'for <var> in <iterable> { ... }'";

    const char *fname = p->filename ? p->filename : "<spl>";
    snprintf(p->error_msg, sizeof(p->error_msg),
             "\033[1;31merror\033[0m: %s (got %s)\n"
             "  \033[1;34m-->\033[0m %s:%zu:%zu\n"
             "   \033[1;34m|\033[0m\n"
             "%3zu \033[1;34m|\033[0m %s\n"
             "   \033[1;34m|\033[0m %s\033[1;31m^\033[0m\n"
             "   \033[1;32mhelp\033[0m: %s",
             msg, spl_token_type_name(tok->type),
             fname, tok->line, tok->column,
             tok->line, line_buf,
             caret_pad, help);
}

static void advance(Parser *p) {
    if (p->has_next) {
        p->current = p->next;
        p->has_next = false;
    } else {
        p->current = spl_lexer_next(&p->lexer);
    }
    if (p->current.type == TOK_ERROR && !p->had_error) {
        parser_error(p, &p->current, "Lexer error");
    }
}

static SplToken peek_next(Parser *p) {
    if (!p->has_next) {
        p->next = spl_lexer_next(&p->lexer);
        p->has_next = true;
    }
    return p->next;
}

static void skip_newlines(Parser *p) {
    while (p->current.type == TOK_NEWLINE) {
        advance(p);
    }
}

static void skip_separators(Parser *p) {
    while (p->current.type == TOK_NEWLINE || p->current.type == TOK_SEMICOLON) {
        advance(p);
    }
}

static bool match(Parser *p, SplTokenType type) {
    if (p->current.type == type) {
        advance(p);
        return true;
    }
    return false;
}

static bool expect(Parser *p, SplTokenType type, const char *msg) {
    if (p->current.type == type) {
        advance(p);
        return true;
    }
    parser_error(p, &p->current, msg);
    return false;
}

/* ---- Forward Declarations ---- */
static SplAstNode *parse_expr(Parser *p);
static SplAstNode *parse_stmt(Parser *p);
static SplAstNode *parse_block(Parser *p);

/* ---- String Unescaping ---- */
static char *unescape_string(const char *raw, size_t raw_len, size_t *out_len) {
    /* raw includes surrounding quotes if lexer included them; handle both */
    size_t start = 0;
    size_t end = raw_len;
    if (raw_len >= 2 && ((raw[0] == '"' && raw[raw_len - 1] == '"') ||
                          (raw[0] == '\'' && raw[raw_len - 1] == '\''))) {
        start = 1;
        end = raw_len - 1;
    }
    char *buf = (char *)malloc(end - start + 1);
    if (!buf) return NULL;
    size_t j = 0;
    for (size_t i = start; i < end; i++) {
        if (raw[i] == '\\' && i + 1 < end) {
            i++;
            switch (raw[i]) {
                case 'n': buf[j++] = '\n'; break;
                case 't': buf[j++] = '\t'; break;
                case 'r': buf[j++] = '\r'; break;
                case '\\': buf[j++] = '\\'; break;
                case '"': buf[j++] = '"'; break;
                case '\'': buf[j++] = '\''; break;
                case '0': buf[j++] = '\0'; break;
                default: buf[j++] = raw[i]; break;
            }
        } else {
            buf[j++] = raw[i];
        }
    }
    buf[j] = '\0';
    *out_len = j;
    return buf;
}

/* ---- Expressions ---- */

static SplAstNode *parse_array(Parser *p) {
    SplToken tok = p->current;
    advance(p); /* '[' */
    if (p->current.type == TOK_LBRACKET) {
        advance(p); /* second '[' -> [[ expr ]] guard/assert */
        skip_newlines(p);
        SplAstNode *cond = parse_expr(p);
        skip_newlines(p);
        expect(p, TOK_RBRACKET, "Expected ']' in double-bracket guard");
        expect(p, TOK_RBRACKET, "Expected ']]' to close double-bracket guard");
        SplAstNode *node = ast_new(AST_ASSERT, (int)tok.line, (int)tok.column);
        node->as.assert_stmt.cond = cond;
        return node;
    }
    SplAstNode *arr = ast_new(AST_ARRAY, (int)tok.line, (int)tok.column);
    skip_newlines(p);
    while (p->current.type != TOK_RBRACKET && p->current.type != TOK_EOF && !p->had_error) {
        SplAstNode *elem = parse_expr(p);
        if (elem) node_list_push(&arr->as.list, elem);
        skip_newlines(p);
        if (!match(p, TOK_COMMA)) break;
        skip_newlines(p);
    }
    expect(p, TOK_RBRACKET, "Expected ']' after array elements");
    return arr;
}

static SplAstNode *parse_map_or_lambda_block(Parser *p) {
    SplToken tok = p->current;
    SplToken next = peek_next(p);

    /* Empty {} -> empty map */
    if (next.type == TOK_RBRACE) {
        advance(p); /* '{' */
        advance(p); /* '}' */
        return ast_new(AST_MAP, (int)tok.line, (int)tok.column);
    }

    /* Check if this is a map literal: { ident: ... } or { "str": ... } */
    bool is_map = false;
    if (next.type == TOK_STRING || next.type == TOK_IDENT) {
        /* We can't peek 2 tokens ahead without modifying lexer, so save lexer state */
        Parser saved = *p;
        advance(p); /* '{' */
        skip_newlines(p);
        if ((p->current.type == TOK_STRING || p->current.type == TOK_IDENT) &&
            peek_next(p).type == TOK_COLON) {
            is_map = true;
        }
        *p = saved;
    }

    if (is_map) {
        advance(p); /* '{' */
        SplAstNode *map = ast_new(AST_MAP, (int)tok.line, (int)tok.column);
        skip_newlines(p);
        while (p->current.type != TOK_RBRACE && p->current.type != TOK_EOF && !p->had_error) {
            SplAstNode *key = NULL;
            if (p->current.type == TOK_IDENT) {
                key = ast_new(AST_STRING, (int)p->current.line, (int)p->current.column);
                key->as.str_val.data = spl_strndup(p->current.start, p->current.length);
                key->as.str_val.len = p->current.length;
                advance(p);
            } else if (p->current.type == TOK_STRING) {
                key = ast_new(AST_STRING, (int)p->current.line, (int)p->current.column);
                key->as.str_val.data = unescape_string(p->current.start, p->current.length, &key->as.str_val.len);
                advance(p);
            } else {
                parser_error(p, &p->current, "Expected map key (identifier or string)");
                break;
            }
            expect(p, TOK_COLON, "Expected ':' after map key");
            skip_newlines(p);
            SplAstNode *val = parse_expr(p);
            map_entries_push(&map->as.map, key, val);
            skip_newlines(p);
            if (!match(p, TOK_COMMA)) break;
            skip_newlines(p);
        }
        expect(p, TOK_RBRACE, "Expected '}' after map literal");
        return map;
    }

    /* Otherwise, it's a callback/lambda block: { stmts... } */
    SplAstNode *lam = ast_new(AST_LAMBDA, (int)tok.line, (int)tok.column);
    lam->as.lambda.body = parse_block(p);
    return lam;
}

static SplAstNode *parse_paren_or_lambda(Parser *p) {
    SplToken tok = p->current;
    /* Try to detect (param1, param2) -> { ... } vs (expr) */
    Parser saved = *p;
    advance(p); /* '(' */
    bool maybe_params = true;
    SplStrList params = {0};

    skip_newlines(p);
    if (p->current.type != TOK_RPAREN) {
        while (p->current.type == TOK_IDENT) {
            str_list_push(&params, spl_strndup(p->current.start, p->current.length));
            advance(p);
            skip_newlines(p);
            if (!match(p, TOK_COMMA)) break;
            skip_newlines(p);
        }
        if (p->current.type != TOK_RPAREN) {
            maybe_params = false;
        }
    }
    if (maybe_params && p->current.type == TOK_RPAREN) {
        advance(p); /* ')' */
        if (p->current.type == TOK_ARROW) {
            advance(p); /* '->' */
            skip_newlines(p);
            SplAstNode *lam = ast_new(AST_LAMBDA, (int)tok.line, (int)tok.column);
            lam->as.lambda.params = params;
            lam->as.lambda.body = parse_block(p);
            return lam;
        }
    }

    /* Not a lambda; restore and parse parenthesized expression */
    str_list_free(&params);
    *p = saved;
    advance(p); /* '(' */
    skip_newlines(p);
    SplAstNode *expr = parse_expr(p);
    skip_newlines(p);
    expect(p, TOK_RPAREN, "Expected ')' after expression");
    return expr;
}

static SplAstNode *parse_primary(Parser *p) {
    SplToken tok = p->current;
    switch (tok.type) {
        case TOK_INT: {
            advance(p);
            SplAstNode *n = ast_new(AST_INT, (int)tok.line, (int)tok.column);
            char *tmp = spl_strndup(tok.start, tok.length);
            n->as.int_val = strtoll(tmp, NULL, 10);
            free(tmp);
            return n;
        }
        case TOK_FLOAT: {
            advance(p);
            SplAstNode *n = ast_new(AST_FLOAT, (int)tok.line, (int)tok.column);
            char *tmp = spl_strndup(tok.start, tok.length);
            n->as.float_val = strtod(tmp, NULL);
            free(tmp);
            return n;
        }
        case TOK_STRING: {
            advance(p);
            SplAstNode *n = ast_new(AST_STRING, (int)tok.line, (int)tok.column);
            n->as.str_val.data = unescape_string(tok.start, tok.length, &n->as.str_val.len);
            return n;
        }
        case TOK_TRUE:
        case TOK_FALSE: {
            advance(p);
            SplAstNode *n = ast_new(AST_BOOL, (int)tok.line, (int)tok.column);
            n->as.bool_val = (tok.type == TOK_TRUE);
            return n;
        }
        case TOK_NULL: {
            advance(p);
            return ast_new(AST_NULL, (int)tok.line, (int)tok.column);
        }
        case TOK_IDENT:
        case TOK_DF: {
            advance(p);
            SplAstNode *n = ast_new(AST_IDENT, (int)tok.line, (int)tok.column);
            n->as.ident = spl_strndup(tok.start, tok.length);
            return n;
        }
        case TOK_LPAREN:
            return parse_paren_or_lambda(p);
        case TOK_LBRACKET:
            return parse_array(p);
        case TOK_LBRACE:
            return parse_map_or_lambda_block(p);
        case TOK_ARROW: {
            advance(p); /* '->' */
            skip_newlines(p);
            SplAstNode *lam = ast_new(AST_LAMBDA, (int)tok.line, (int)tok.column);
            lam->as.lambda.body = parse_block(p);
            return lam;
        }
        default:
            parser_error(p, &tok, "Unexpected token in expression");
            advance(p);
            return NULL;
    }
}

static SplAstNode *parse_postfix(Parser *p) {
    SplAstNode *expr = parse_primary(p);
    while (!p->had_error) {
        if (p->current.type == TOK_LPAREN) {
            SplToken tok = p->current;
            advance(p); /* '(' */
            SplAstNode *call = ast_new(AST_CALL, (int)tok.line, (int)tok.column);
            call->as.call.callee = expr;
            skip_newlines(p);
            while (p->current.type != TOK_RPAREN && p->current.type != TOK_EOF && !p->had_error) {
                SplAstNode *arg = parse_expr(p);
                if (arg) node_list_push(&call->as.call.args, arg);
                skip_newlines(p);
                if (!match(p, TOK_COMMA)) break;
                skip_newlines(p);
            }
            expect(p, TOK_RPAREN, "Expected ')' after arguments");
            expr = call;
        } else if (p->current.type == TOK_DOT) {
            SplToken tok = p->current;
            advance(p); /* '.' */
            if (p->current.type != TOK_IDENT) {
                parser_error(p, &p->current, "Expected property name after '.'");
                break;
            }
            SplAstNode *mem = ast_new(AST_MEMBER, (int)tok.line, (int)tok.column);
            mem->as.member.object = expr;
            mem->as.member.property = spl_strndup(p->current.start, p->current.length);
            advance(p);
            expr = mem;
        } else if (p->current.type == TOK_LBRACKET) {
            SplToken tok = p->current;
            advance(p); /* '[' */
            skip_newlines(p);
            SplAstNode *idx = parse_expr(p);
            skip_newlines(p);
            expect(p, TOK_RBRACKET, "Expected ']' after index");
            SplAstNode *node = ast_new(AST_INDEX, (int)tok.line, (int)tok.column);
            node->as.index.object = expr;
            node->as.index.index = idx;
            expr = node;
        } else {
            break;
        }
    }
    return expr;
}

static SplAstNode *parse_unary(Parser *p) {
    if (p->current.type == TOK_MINUS || p->current.type == TOK_BANG) {
        SplToken tok = p->current;
        advance(p);
        SplAstNode *n = ast_new(AST_UNARY, (int)tok.line, (int)tok.column);
        n->as.unary.op = (tok.type == TOK_MINUS) ? OP_NEG : OP_NOT;
        n->as.unary.operand = parse_unary(p);
        return n;
    }
    return parse_postfix(p);
}

static SplAstNode *parse_factor(Parser *p) {
    SplAstNode *left = parse_unary(p);
    while (p->current.type == TOK_STAR || p->current.type == TOK_SLASH || p->current.type == TOK_PERCENT) {
        SplToken tok = p->current;
        advance(p);
        SplAstNode *right = parse_unary(p);
        SplAstNode *bin = ast_new(AST_BINARY, (int)tok.line, (int)tok.column);
        bin->as.binary.op = (tok.type == TOK_STAR) ? OP_MUL : (tok.type == TOK_SLASH ? OP_DIV : OP_MOD);
        bin->as.binary.left = left;
        bin->as.binary.right = right;
        left = bin;
    }
    return left;
}

static SplAstNode *parse_term(Parser *p) {
    SplAstNode *left = parse_factor(p);
    while (p->current.type == TOK_PLUS || p->current.type == TOK_MINUS) {
        SplToken tok = p->current;
        advance(p);
        SplAstNode *right = parse_factor(p);
        SplAstNode *bin = ast_new(AST_BINARY, (int)tok.line, (int)tok.column);
        bin->as.binary.op = (tok.type == TOK_PLUS) ? OP_ADD : OP_SUB;
        bin->as.binary.left = left;
        bin->as.binary.right = right;
        left = bin;
    }
    return left;
}

static SplAstNode *parse_comparison(Parser *p) {
    SplAstNode *left = parse_term(p);
    while (p->current.type == TOK_LT || p->current.type == TOK_LT_EQ ||
           p->current.type == TOK_GT || p->current.type == TOK_GT_EQ) {
        SplToken tok = p->current;
        advance(p);
        SplAstNode *right = parse_term(p);
        SplAstNode *bin = ast_new(AST_BINARY, (int)tok.line, (int)tok.column);
        if (tok.type == TOK_LT) bin->as.binary.op = OP_LT;
        else if (tok.type == TOK_LT_EQ) bin->as.binary.op = OP_LTE;
        else if (tok.type == TOK_GT) bin->as.binary.op = OP_GT;
        else bin->as.binary.op = OP_GTE;
        bin->as.binary.left = left;
        bin->as.binary.right = right;
        left = bin;
    }
    return left;
}

static SplAstNode *parse_equality(Parser *p) {
    SplAstNode *left = parse_comparison(p);
    while (p->current.type == TOK_EQ_EQ || p->current.type == TOK_BANG_EQ) {
        SplToken tok = p->current;
        advance(p);
        SplAstNode *right = parse_comparison(p);
        SplAstNode *bin = ast_new(AST_BINARY, (int)tok.line, (int)tok.column);
        bin->as.binary.op = (tok.type == TOK_EQ_EQ) ? OP_EQ : OP_NEQ;
        bin->as.binary.left = left;
        bin->as.binary.right = right;
        left = bin;
    }
    return left;
}

static SplAstNode *parse_and(Parser *p) {
    SplAstNode *left = parse_equality(p);
    while (p->current.type == TOK_AMP_AMP) {
        SplToken tok = p->current;
        advance(p);
        SplAstNode *right = parse_equality(p);
        SplAstNode *bin = ast_new(AST_BINARY, (int)tok.line, (int)tok.column);
        bin->as.binary.op = OP_AND;
        bin->as.binary.left = left;
        bin->as.binary.right = right;
        left = bin;
    }
    return left;
}

static SplAstNode *parse_or(Parser *p) {
    SplAstNode *left = parse_and(p);
    while (p->current.type == TOK_PIPE_PIPE) {
        SplToken tok = p->current;
        advance(p);
        SplAstNode *right = parse_and(p);
        SplAstNode *bin = ast_new(AST_BINARY, (int)tok.line, (int)tok.column);
        bin->as.binary.op = OP_OR;
        bin->as.binary.left = left;
        bin->as.binary.right = right;
        left = bin;
    }
    return left;
}

static SplAstNode *parse_assign(Parser *p) {
    SplAstNode *left = parse_or(p);
    if (p->current.type == TOK_EQ || p->current.type == TOK_PLUS_EQ || p->current.type == TOK_MINUS_EQ) {
        SplToken tok = p->current;
        advance(p);
        SplAstNode *val = parse_assign(p);
        if (left && left->kind != AST_IDENT && left->kind != AST_MEMBER && left->kind != AST_INDEX) {
            parser_error(p, &tok, "Invalid assignment target");
            spl_ast_free(left);
            spl_ast_free(val);
            return NULL;
        }
        SplAstNode *asg = ast_new(AST_ASSIGN, (int)tok.line, (int)tok.column);
        asg->as.assign.op = (tok.type == TOK_EQ) ? OP_ASSIGN :
                            (tok.type == TOK_PLUS_EQ ? OP_ADD_ASSIGN : OP_SUB_ASSIGN);
        asg->as.assign.target = left;
        asg->as.assign.value = val;
        return asg;
    }
    return left;
}

static SplAstNode *parse_expr(Parser *p) {
    return parse_assign(p);
}

/* ---- Statements ---- */

static SplAstNode *parse_block(Parser *p) {
    SplToken tok = p->current;
    expect(p, TOK_LBRACE, "Expected '{'");
    bool double_brace = false;
    if (p->current.type == TOK_LBRACE) {
        double_brace = true;
        advance(p);
    }
    SplAstNode *blk = ast_new(AST_BLOCK, (int)tok.line, (int)tok.column);
    skip_separators(p);
    while (p->current.type != TOK_RBRACE && p->current.type != TOK_EOF && !p->had_error) {
        SplAstNode *st = parse_stmt(p);
        if (st) node_list_push(&blk->as.list, st);
        skip_separators(p);
    }
    expect(p, TOK_RBRACE, "Expected '}'");
    if (double_brace) {
        skip_newlines(p);
        expect(p, TOK_RBRACE, "Expected '}}' to close double-brace block");
    }
    return blk;
}

static SplAstNode *parse_fn_decl(Parser *p) {
    SplToken tok = p->current;
    advance(p); /* 'df' */
    if (p->current.type != TOK_IDENT) {
        parser_error(p, &p->current, "Expected function name after 'df'");
        return NULL;
    }
    SplAstNode *fn = ast_new(AST_FN_DECL, (int)tok.line, (int)tok.column);
    fn->as.fn_decl.name = spl_strndup(p->current.start, p->current.length);
    advance(p);

    expect(p, TOK_LPAREN, "Expected '(' after function name");
    skip_newlines(p);
    while (p->current.type == TOK_IDENT && !p->had_error) {
        str_list_push(&fn->as.fn_decl.params, spl_strndup(p->current.start, p->current.length));
        advance(p);
        skip_newlines(p);
        if (!match(p, TOK_COMMA)) break;
        skip_newlines(p);
    }
    expect(p, TOK_RPAREN, "Expected ')' after parameters");
    skip_newlines(p);
    fn->as.fn_decl.body = parse_block(p);
    return fn;
}

static SplAstNode *parse_if(Parser *p) {
    SplToken tok = p->current;
    advance(p); /* 'if' */
    SplAstNode *node = ast_new(AST_IF, (int)tok.line, (int)tok.column);
    node->as.if_stmt.cond = parse_expr(p);
    skip_newlines(p);
    node->as.if_stmt.then_branch = parse_block(p);
    skip_newlines(p);
    if (match(p, TOK_ELSE)) {
        skip_newlines(p);
        if (p->current.type == TOK_IF) {
            node->as.if_stmt.else_branch = parse_if(p);
        } else {
            node->as.if_stmt.else_branch = parse_block(p);
        }
    }
    return node;
}

static SplAstNode *parse_while(Parser *p) {
    SplToken tok = p->current;
    advance(p); /* 'while' */
    SplAstNode *node = ast_new(AST_WHILE, (int)tok.line, (int)tok.column);
    node->as.while_stmt.cond = parse_expr(p);
    skip_newlines(p);
    node->as.while_stmt.body = parse_block(p);
    return node;
}

static SplAstNode *parse_for(Parser *p) {
    SplToken tok = p->current;
    advance(p); /* 'for' */
    if (p->current.type != TOK_IDENT) {
        parser_error(p, &p->current, "Expected loop variable after 'for'");
        return NULL;
    }
    SplAstNode *node = ast_new(AST_FOR, (int)tok.line, (int)tok.column);
    node->as.for_stmt.var_name = spl_strndup(p->current.start, p->current.length);
    advance(p);
    expect(p, TOK_IN, "Expected 'in' after loop variable");
    node->as.for_stmt.iterable = parse_expr(p);
    skip_newlines(p);
    node->as.for_stmt.body = parse_block(p);
    return node;
}

static SplAstNode *parse_return(Parser *p) {
    SplToken tok = p->current;
    advance(p); /* 'return' */
    SplAstNode *node = ast_new(AST_RETURN, (int)tok.line, (int)tok.column);
    if (p->current.type != TOK_NEWLINE && p->current.type != TOK_SEMICOLON &&
        p->current.type != TOK_RBRACE && p->current.type != TOK_EOF) {
        node->as.ret.value = parse_expr(p);
    }
    return node;
}

static char *parse_dotted_name(Parser *p) {
    if (p->current.type != TOK_IDENT) {
        parser_error(p, &p->current, "Expected identifier");
        return NULL;
    }
    size_t cap = 64;
    size_t len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) return NULL;

    while (true) {
        if (len + p->current.length + 2 > cap) {
            cap = (len + p->current.length + 2) * 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) { free(buf); return NULL; }
            buf = nb;
        }
        memcpy(buf + len, p->current.start, p->current.length);
        len += p->current.length;
        advance(p);
        if (p->current.type == TOK_DOT && peek_next(p).type == TOK_IDENT) {
            buf[len++] = '.';
            advance(p); /* '.' */
        } else {
            break;
        }
    }
    buf[len] = '\0';
    return buf;
}

static SplAstNode *parse_import(Parser *p) {
    SplToken tok = p->current;
    advance(p); /* 'import' */
    SplAstNode *node = ast_new(AST_IMPORT, (int)tok.line, (int)tok.column);
    node->as.import_stmt.lib_name = parse_dotted_name(p);

    expect(p, TOK_TO, "Expected 'to' after library name in import");
    node->as.import_stmt.target_pkg = parse_dotted_name(p);
    expect(p, TOK_COMMA, "Expected ',' after package name in import");
    node->as.import_stmt.target_file = parse_dotted_name(p);

    skip_newlines(p);
    expect(p, TOK_LBRACE, "Expected '{' after import target");
    skip_newlines(p);

    char *block_lib = parse_dotted_name(p);
    if (block_lib && node->as.import_stmt.lib_name &&
        strcmp(block_lib, node->as.import_stmt.lib_name) != 0) {
        parser_error(p, &p->current, "Import block library name does not match");
    }
    free(block_lib);

    skip_newlines(p);
    expect(p, TOK_LBRACE, "Expected '{' after library name in import block");
    skip_newlines(p);
    expect(p, TOK_IMPORT, "Expected 'import' keyword inside import block");
    skip_newlines(p);
    expect(p, TOK_RBRACE, "Expected '}' at end of import block");

    return node;
}

static SplAstNode *parse_stmt(Parser *p) {
    switch (p->current.type) {
        case TOK_DF:
            /* df.Window(...) is a call expression; df name(...) { ... } is a function decl */
            if (peek_next(p).type == TOK_IDENT) {
                return parse_fn_decl(p);
            }
            break;
        case TOK_IF:
            return parse_if(p);
        case TOK_WHILE:
            return parse_while(p);
        case TOK_FOR:
            return parse_for(p);
        case TOK_RETURN:
            return parse_return(p);
        case TOK_IMPORT:
            return parse_import(p);
        case TOK_LBRACE:
            return parse_block(p);
        default:
            break;
    }
    SplToken tok = p->current;
    SplAstNode *expr = parse_expr(p);
    if (!expr) return NULL;
    SplAstNode *stmt = ast_new(AST_EXPR_STMT, (int)tok.line, (int)tok.column);
    stmt->as.expr_stmt.expr = expr;
    return stmt;
}

SplAstNode *spl_parse_with_file(const char *source, const char *filename, SplParseResult *result) {
    if (!source) return NULL;
    Parser p;
    memset(&p, 0, sizeof(p));
    p.filename = filename ? filename : "<spl>";
    spl_lexer_init(&p.lexer, source, strlen(source));
    advance(&p);

    SplAstNode *prog = ast_new(AST_PROGRAM, 1, 1);
    skip_separators(&p);
    while (p.current.type != TOK_EOF && !p.had_error) {
        SplAstNode *st = parse_stmt(&p);
        if (st) node_list_push(&prog->as.list, st);
        skip_separators(&p);
    }

    if (result) {
        result->had_error = p.had_error;
        result->error_line = p.error_line;
        result->error_col = p.error_col;
        snprintf(result->error_msg, sizeof(result->error_msg), "%s", p.error_msg);
    }

    if (p.had_error) {
        spl_ast_free(prog);
        return NULL;
    }
    return prog;
}

SplAstNode *spl_parse(const char *source, SplParseResult *result) {
    return spl_parse_with_file(source, "<spl>", result);
}
