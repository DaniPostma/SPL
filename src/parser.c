/* parser.c — recursive-descent parser for SPL.
 *
 * Enforces the SPL structural rules:
 *   Line 1: spl.<file>.<tag>        file identifier (optional but must be first)
 *   Line 2: pack.age.name           package namespace (all df exports)
 *   Line 3: alias = spl.Widget      optional widget alias
 *   import spl.<lib> to <package>, <filename>
 *   {spl.<lib> {
 *   import}
 */
#include "spl.h"
#include <setjmp.h>

typedef struct {
    Token *t; int pos; const char *file;
    Program *prog;
    /* soft-error mode (language server): collect diagnostics, never exit */
    SplParseDiag *diags; int maxdiags, ndiags;
    jmp_buf recover;
    bool soft;
} Parser;

static Node *parse_stmt(Parser *p);
static Node *parse_expr(Parser *p);
static Node *parse_block(Parser *p);

static Token *peek(Parser *p) { return &p->t[p->pos]; }
static Token *peek2(Parser *p) { return &p->t[p->pos + 1]; }
static bool at(Parser *p, TokType t) { return peek(p)->type == t; }
static bool eat(Parser *p, TokType t) { if (at(p, t)) { p->pos++; return true; } return false; }

static void err_at(Parser *p, const char *msg) {
    if (p->soft) {
        if (p->ndiags < p->maxdiags) {
            SplParseDiag *d = &p->diags[p->ndiags++];
            d->line = peek(p)->line;
            snprintf(d->msg, sizeof(d->msg), "%s (near '%s')", msg,
                     peek(p)->text ? peek(p)->text : "<eof>");
        }
        /* skip to next line and resume */
        int line = peek(p)->line;
        while (peek(p)->type != T_EOF && peek(p)->line == line) p->pos++;
        longjmp(p->recover, 1);
    }
    fprintf(stderr, "spl: parse error in %s:%d — %s (near '%s')\n",
            p->file, peek(p)->line, msg, peek(p)->text ? peek(p)->text : "<eof>");
    exit(1);
}
static void expect(Parser *p, TokType t, const char *what) {
    if (!eat(p, t)) err_at(p, what);
}

Node *node_new(NodeType t, int line) {
    Node *n = xmalloc(sizeof(Node));
    memset(n, 0, sizeof(Node));
    n->type = t; n->line = line;
    return n;
}
void node_add(Node *n, Node *kid) {
    if (n->nkids == n->kcap) { n->kcap = n->kcap ? n->kcap * 2 : 8; n->kids = xrealloc(n->kids, n->kcap * sizeof(Node *)); }
    n->kids[n->nkids++] = kid;
}

/* dotted-name helper: returns malloc'd "a.b.c" text (same line only) */
static char *parse_dotted(Parser *p) {
    char buf[512]; int i = 0;
    if (!at(p, T_IDENT)) err_at(p, "expected identifier");
    Token *t = peek(p);
    int start_line = t->line;
    i += snprintf(buf + i, sizeof(buf) - i, "%s", t->text);
    p->pos++;
    while (at(p, T_DOT) && peek2(p)->type == T_IDENT && peek(p)->line == start_line) {
        p->pos++; /* dot */
        i += snprintf(buf + i, sizeof(buf) - i, ".%s", peek(p)->text);
        p->pos++;
        if (i >= 500) break;
    }
    return xstrdup(buf);
}

/* ---------- header detection ----------
 * A header line is a bare dotted identifier statement (no '=' / '(' after).
 * Line 1 must start with "spl." for the file tag.
 */
static bool is_bare_dotted(Parser *p) {
    return at(p, T_IDENT) && peek2(p)->type == T_DOT;
}

/* Parse the optional 3-line header. Returns number of header lines consumed. */
static int parse_header(Parser *p) {
    int consumed = 0;
    /* save point */
    int save = p->pos;

    /* Line 1: spl.<file>.<tag> */
    if (is_bare_dotted(p)) {
        char *d = parse_dotted(p);
        if (!strncmp(d, "spl.", 4)) {
            p->prog->file_tag = d;
            consumed++;
        } else {
            /* a bare dotted line that is not the file tag: treat as package (line 2) */
            p->prog->package = d;
            consumed++;
            goto line3;
        }
        /* Line 2: package namespace */
        if (is_bare_dotted(p)) {
            p->prog->package = parse_dotted(p);
            consumed++;
        }
    line3:
        /* Line 3: alias = spl.Widget  (possibly several alias lines).
         * Only `ident = spl.<dotted>` followed by a statement boundary is an
         * alias; anything else (e.g. c = spl.colors.hex(1,2,3)) backtracks
         * and parses as a normal statement. */
        while (at(p, T_IDENT) && peek2(p)->type == T_EQ) {
            int save3 = p->pos;
            p->pos += 2; /* ident = */
            if (!at(p, T_IDENT)) { p->pos = save3; break; }
            char *w = parse_dotted(p);
            bool ok_alias = !strncmp(w, "spl.", 4);
            int after = peek(p)->type;
            bool boundary = (after == T_EOF || after == T_KW_IMPORT || after == T_KW_DF ||
                             after == T_KW_IF || after == T_KW_WHILE || after == T_KW_FOR ||
                             after == T_KW_RETURN || after == T_RBRACE ||
                             (after == T_IDENT && peek2(p)->line > peek(p)->line));
            if (!ok_alias || !boundary) { p->pos = save3; break; }
            Node *n = node_new(N_ALIAS, peek(p)->line);
            n->op = xstrdup(p->t[save3].text);
            node_add(n, node_new(N_STR, n->line));  /* marker */
            n->kids[0]->op = w;                      /* widget dotted path in kid op */
            node_add(p->prog->aliases, n);
            consumed++;
        }
    } else {
        p->pos = save;
    }
    return consumed;
}

static Node *parse_import(Parser *p) {
    int line = peek(p)->line;
    expect(p, T_KW_IMPORT, "expected 'import'");
    char *lib = parse_dotted(p);
    expect(p, T_KW_TO, "expected 'to' in import statement");
    char *pkg = parse_dotted(p);
    expect(p, T_COMMA, "expected ',' before filename in import statement");
    char *file;
    if (at(p, T_STRING)) { file = peek(p)->text; p->pos++; }
    else file = parse_dotted(p);

    /* optional activation block:  {spl.<lib> {  import}  }   (2nd '}' optional) */
    if (at(p, T_LBRACE)) {
        p->pos++;
        char *lib2 = parse_dotted(p);
        (void)lib2;
        expect(p, T_LBRACE, "expected '{' in import activation block");
        expect(p, T_KW_IMPORT, "expected 'import' inside activation block");
        expect(p, T_RBRACE, "expected '}' closing activation block");
        eat(p, T_RBRACE);   /* optional outer close */
    }
    Node *n = node_new(N_IMPORT, line);
    n->op = lib;                                   /* spl.<lib> */
    node_add(n, node_new(N_STR, line));
    n->kids[0]->op = pkg;                          /* target package */
    node_add(n, node_new(N_STR, line));
    n->kids[0]->op = file;                         /* target file */
    return n;
}

static Node *parse_maplit(Parser *p) {
    Node *m = node_new(N_MAP, peek(p)->line);
    p->pos++;
    while (!at(p, T_RBRACE)) {
        char *key;
        if (at(p, T_IDENT)) key = xstrdup(peek(p)->text);
        else if (at(p, T_STRING)) key = xstrdup(peek(p)->text);
        else err_at(p, "expected map key");
        p->pos++;
        expect(p, T_COLON, "expected ':' after map key");
        node_add(m, node_new(N_STR, m->line)), m->kids[m->nkids - 1]->op = key;
        node_add(m, parse_expr(p));
        if (!eat(p, T_COMMA)) break;
    }
    expect(p, T_RBRACE, "expected '}' to close map");
    return m;
}

static Node *parse_primary(Parser *p) {
    Token *t = peek(p);
    int line = t->line;
    switch (t->type) {
    case T_NUMBER: { Node *n = node_new(N_NUM, line); n->num = t->num; p->pos++; return n; }
    case T_STRING: { Node *n = node_new(N_STR, line); n->op = xstrdup(t->text); p->pos++; return n; }
    case T_KW_TRUE:  { Node *n = node_new(N_BOOL, line); n->num = 1; p->pos++; return n; }
    case T_KW_FALSE: { Node *n = node_new(N_BOOL, line); n->num = 0; p->pos++; return n; }
    case T_KW_NULL:  { p->pos++; return node_new(N_NULLLIT, line); }
    case T_IDENT:    { Node *n = node_new(N_IDENT, line); n->op = xstrdup(t->text); p->pos++; return n; }
    case T_LPAREN:   { p->pos++; Node *e = parse_expr(p); expect(p, T_RPAREN, "expected ')'"); return e; }
    case T_LBRACKET: {
        Node *n = node_new(N_LIST, line); p->pos++;
        while (!at(p, T_RBRACKET)) { node_add(n, parse_expr(p)); if (!eat(p, T_COMMA)) break; }
        expect(p, T_RBRACKET, "expected ']' to close list");
        return n;
    }
    case T_LBRACE:   return parse_maplit(p);
    case T_MINUS:    { Node *n = node_new(N_UNOP, line); n->op = "-"; p->pos++; node_add(n, parse_primary(p)); return n; }
    case T_NOT:      { Node *n = node_new(N_UNOP, line); n->op = "!"; p->pos++; node_add(n, parse_primary(p)); return n; }
    case T_ARROW: {  /* lambda: -> { ... } */
        p->pos++;
        Node *n = node_new(N_LAMBDA, line);
        expect(p, T_LBRACE, "expected '{' after '->'");
        node_add(n, parse_block(p));
        return n;
    }
    default: err_at(p, "unexpected token"); return NULL;
    }
}

static Node *parse_postfix(Parser *p) {
    Node *e = parse_primary(p);
    for (;;) {
        int line = peek(p)->line;
        if (eat(p, T_DOT)) {
            if (!at(p, T_IDENT)) err_at(p, "expected member name after '.'");
            Node *m = node_new(N_MEMBER, line);
            m->op = xstrdup(peek(p)->text);
            p->pos++;
            node_add(m, e);
            e = m;
            /* method call immediately: a.b( */
            if (at(p, T_LPAREN)) {
                Node *c = node_new(N_CALL, line);
                node_add(c, e);
                p->pos++;
                while (!at(p, T_RPAREN)) { node_add(c, parse_expr(p)); if (!eat(p, T_COMMA)) break; }
                expect(p, T_RPAREN, "expected ')' after arguments");
                e = c;
            }
            continue;
        }
        if (at(p, T_LPAREN)) {
            Node *c = node_new(N_CALL, line);
            node_add(c, e);
            p->pos++;
            while (!at(p, T_RPAREN)) { node_add(c, parse_expr(p)); if (!eat(p, T_COMMA)) break; }
            expect(p, T_RPAREN, "expected ')' after arguments");
            e = c;
            continue;
        }
        if (at(p, T_LBRACKET)) {
            p->pos++;
            Node *ix = node_new(N_INDEX, line);
            node_add(ix, e);
            node_add(ix, parse_expr(p));
            expect(p, T_RBRACKET, "expected ']' after index");
            e = ix;
            continue;
        }
        break;
    }
    return e;
}

static Node *parse_bin(Parser *p, int lvl) {
    static const struct { TokType t; const char *op; } levels[][6] = {
        { { T_OR, "||" }, { 0 } },
        { { T_AND, "&&" }, { 0 } },
        { { T_EQEQ, "==" }, { T_NEQ, "!=" }, { 0 } },
        { { T_LT, "<" }, { T_LE, "<=" }, { T_GT, ">" }, { T_GE, ">=" }, { 0 } },
        { { T_PLUS, "+" }, { T_MINUS, "-" }, { 0 } },
        { { T_STAR, "*" }, { T_SLASH, "/" }, { T_PERCENT, "%" }, { 0 } },
    };
    if (lvl > 5) return parse_postfix(p);
    Node *left = parse_bin(p, lvl + 1);
    for (;;) {
        bool matched = false;
        for (int i = 0; i < 6 && levels[lvl][i].t; i++) {
            if (at(p, levels[lvl][i].t)) {
                int line = peek(p)->line;
                p->pos++;
                Node *n = node_new(N_BINOP, line);
                n->op = (char *)levels[lvl][i].op;
                node_add(n, left);
                node_add(n, parse_bin(p, lvl + 1));
                left = n;
                matched = true;
                break;
            }
        }
        if (!matched) return left;
    }
}

static Node *parse_expr(Parser *p) { return parse_bin(p, 0); }

static Node *parse_block(Parser *p) {
    Node *blk = node_new(N_BLOCK, peek(p)->line);
    while (!at(p, T_RBRACE) && !at(p, T_EOF)) node_add(blk, parse_stmt(p));
    expect(p, T_RBRACE, "expected '}' to close block");
    return blk;
}

static Node *parse_stmt(Parser *p) {
    Token *t = peek(p);
    int line = t->line;

    if (t->type == T_KW_IMPORT) return parse_import(p);

    if (t->type == T_KW_DF) {
        /* df name(params) { body } */
        p->pos++;
        if (!at(p, T_IDENT)) err_at(p, "expected function name after 'df'");
        Node *n = node_new(N_FUNCDEF, line);
        n->op = xstrdup(peek(p)->text);
        p->pos++;
        expect(p, T_LPAREN, "expected '(' after function name");
        Node *params = node_new(N_LIST, line);
        while (!at(p, T_RPAREN)) {
            if (!at(p, T_IDENT)) err_at(p, "expected parameter name");
            Node *pn = node_new(N_IDENT, line);
            pn->op = xstrdup(peek(p)->text);
            node_add(params, pn);
            p->pos++;
            if (!eat(p, T_COMMA)) break;
        }
        expect(p, T_RPAREN, "expected ')' after parameters");
        node_add(n, params);
        expect(p, T_LBRACE, "expected '{' to open function body");
        node_add(n, parse_block(p));
        return n;
    }

    if (t->type == T_KW_IF) {
        p->pos++;
        Node *n = node_new(N_IF, line);
        expect(p, T_LPAREN, "expected '(' after 'if'");
        node_add(n, parse_expr(p));
        expect(p, T_RPAREN, "expected ')' after if condition");
        expect(p, T_LBRACE, "expected '{' to open if body");
        node_add(n, parse_block(p));
        if (eat(p, T_KW_ELSE)) {
            if (at(p, T_KW_IF)) {
                /* else if (...) { ... } — parse the chained if as the else body */
                Node *blk = node_new(N_BLOCK, peek(p)->line);
                node_add(blk, parse_stmt(p));
                node_add(n, blk);
            } else {
                expect(p, T_LBRACE, "expected '{' to open else body");
                node_add(n, parse_block(p));
            }
        }
        return n;
    }

    if (t->type == T_KW_WHILE) {
        p->pos++;
        Node *n = node_new(N_WHILE, line);
        expect(p, T_LPAREN, "expected '(' after 'while'");
        node_add(n, parse_expr(p));
        expect(p, T_RPAREN, "expected ')' after while condition");
        expect(p, T_LBRACE, "expected '{' to open while body");
        node_add(n, parse_block(p));
        return n;
    }

    if (t->type == T_KW_FOR) {
        p->pos++;
        Node *n = node_new(N_FORIN, line);
        if (!at(p, T_IDENT)) err_at(p, "expected loop variable after 'for'");
        n->op = xstrdup(peek(p)->text);
        p->pos++;
        expect(p, T_KW_IN, "expected 'in' in for loop");
        node_add(n, parse_expr(p));
        expect(p, T_LBRACE, "expected '{' to open for body");
        node_add(n, parse_block(p));
        return n;
    }

    if (t->type == T_KW_RETURN) {
        p->pos++;
        Node *n = node_new(N_RETURN, line);
        if (!at(p, T_RBRACE) && !at(p, T_EOF)) node_add(n, parse_expr(p));
        return n;
    }

    /* expression / assignment */
    Node *e = parse_expr(p);
    if (at(p, T_EQ)) {
        p->pos++;
        Node *n = node_new(N_ASSIGN, line);
        node_add(n, e);
        node_add(n, parse_expr(p));
        return n;
    }
    /* compound assignment: x += e  ==  x = x + e */
    if (at(p, T_PLUSEQ) || at(p, T_MINUSEQ)) {
        int op = peek(p)->type;
        p->pos++;
        Node *n = node_new(N_ASSIGN, line);
        Node *copy = xmalloc(sizeof(Node));
        *copy = *e;                       /* shallow copy of the target expr */
        node_add(n, e);
        Node *bin = node_new(N_BINOP, line);
        bin->op = xstrdup(op == T_PLUSEQ ? "+" : "-");
        node_add(bin, copy);
        node_add(bin, parse_expr(p));
        node_add(n, bin);
        return n;
    }
    return e;
}

Program *parse_source(const char *src, const char *filename) {
    int nd = 0;
    return parse_source_ex(src, filename, NULL, 0, &nd);
}

Program *parse_source_ex(const char *src, const char *filename,
                         SplParseDiag *diags, int maxdiags, int *ndiags) {
    Parser p = {0};
    p.t = lex_all(lex_new(src));
    p.pos = 0;
    p.file = filename;
    p.prog = xmalloc(sizeof(Program));
    memset(p.prog, 0, sizeof(Program));
    p.prog->aliases = node_new(N_BLOCK, 0);
    p.soft = diags != NULL;
    p.diags = diags; p.maxdiags = maxdiags;

    parse_header(&p);

    Node *prog = node_new(N_PROG, 0);
    p.prog->body = prog;
    while (!at(&p, T_EOF)) {
        if (p.soft) {
            if (setjmp(p.recover) != 0) continue;   /* resume after a diag */
        }
        Node *s = parse_stmt(&p);
        if (s->type == N_IMPORT) {
            p.prog->imports = xrealloc(p.prog->imports, (p.prog->nimports + 1) * sizeof(Node *));
            p.prog->imports[p.prog->nimports++] = s;
        } else {
            node_add(prog, s);
        }
    }
    *ndiags = p.ndiags;
    return p.prog;
}
