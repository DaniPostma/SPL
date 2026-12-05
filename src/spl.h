/* spl.h — common definitions for the SPL v2 bootstrap compiler (splc).
 *
 * 100% pure C11. No external dependencies, no scripting-language glue.
 * This is the bootstrap compiler: a future version of splc will be written
 * in SPL itself and compiled once with this binary (self-hosting).
 */
#ifndef SPL_H
#define SPL_H

#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <stdbool.h>

/* ---------------- memory helpers ---------------- */
static inline void *xmalloc(size_t n) { void *p = malloc(n); if (!p) { fprintf(stderr, "spl: out of memory\n"); exit(1); } return p; }
static inline void *xrealloc(void *p, size_t n) { p = realloc(p, n); if (!p) { fprintf(stderr, "spl: out of memory\n"); exit(1); } return p; }
static inline char *xstrdup(const char *s) { char *p = xmalloc(strlen(s) + 1); strcpy(p, s); return p; }

/* ---------------- lexer ---------------- */
typedef enum {
    T_EOF = 0, T_IDENT, T_NUMBER, T_STRING,
    T_LPAREN, T_RPAREN, T_LBRACE, T_RBRACE, T_LBRACKET, T_RBRACKET,
    T_COMMA, T_COLON, T_DOT, T_ARROW,      /* -> */
    T_PLUS, T_MINUS, T_STAR, T_SLASH, T_PERCENT,
    T_PLUSEQ, T_MINUSEQ,
    T_EQ, T_EQEQ, T_NEQ, T_LT, T_LE, T_GT, T_GE,
    T_AND, T_OR, T_NOT,                    /* && || ! */
    T_KW_DF, T_KW_IF, T_KW_ELSE, T_KW_WHILE, T_KW_FOR, T_KW_IN,
    T_KW_RETURN, T_KW_TRUE, T_KW_FALSE, T_KW_NULL, T_KW_IMPORT, T_KW_TO
} TokType;

typedef struct {
    TokType type;
    char *text;      /* ident / string content / op text */
    double num;
    int line;
} Token;

typedef struct {
    Token *toks; int n, cap;
    const char *src; int pos, line;
} Lexer;

Lexer *lex_new(const char *src);
Token *lex_all(Lexer *lx);            /* returns NUL-terminated token array */

/* ---------------- AST ---------------- */
typedef enum {
    N_PROG, N_NUM, N_STR, N_IDENT, N_BOOL, N_NULLLIT,
    N_LIST, N_MAP, N_BINOP, N_UNOP, N_CALL, N_INDEX, N_MEMBER,
    N_ASSIGN, N_BLOCK, N_IF, N_WHILE, N_FORIN, N_RETURN,
    N_FUNCDEF, N_LAMBDA, N_IMPORT, N_FILETAG, N_PACKAGE, N_ALIAS
} NodeType;

typedef struct Node Node;
struct Node {
    NodeType type;
    char *op;             /* binop text, ident name, member name */
    double num;
    Node **kids; int nkids, kcap;
    int line;
};

Node *node_new(NodeType t, int line);
void node_add(Node *n, Node *kid);

typedef struct {
    char *file_tag;        /* spl.main.app        (line 1) */
    char *package;         /* pack.age.app        (line 2) */
    Node *aliases;         /* N_BLOCK of N_ALIAS  (line 3, optional) */
    Node *body;            /* N_PROG */
    Node **imports; int nimports;   /* N_IMPORT nodes */
} Program;

/* parser entry: lex + parse a source file into a Program */
Program *parse_source(const char *src, const char *filename);

/* ---------------- parse diagnostics (for the language server) ----------------
 * parse_source_ex never exits: parse errors are reported as diagnostics and
 * parsing resumes at the next line, returning a partial Program. */
typedef struct { int line; char msg[256]; } SplParseDiag;
Program *parse_source_ex(const char *src, const char *filename,
                         SplParseDiag *diags, int maxdiags, int *ndiags);

/* ---------------- values ---------------- */
typedef struct Value Value;
typedef struct Env Env;
typedef int (*CFunc)(Value **args, int nargs, Value *out, char *errbuf, size_t errsz);

typedef enum { V_NULL, V_BOOL, V_NUM, V_STR, V_LIST, V_MAP, V_FUNC, V_CFUNC, V_WIDGET } VType;

struct Value {
    VType t;
    double num;
    bool b;
    char *str;
    Value **items; int n, cap;            /* list */
    char **keys;  Value **vals; int mn, mcap;  /* map */
    char *name;                            /* func name */
    Node *body; char **params; int nparams, pcap; Env *env;  /* func */
    CFunc fn;                              /* cfunc */
    Value *self;                           /* bound receiver (method) */
    char *wtype;                           /* widget type */
};

Value *val_new(VType t);
Value *val_null(void);
Value *val_bool(bool b);
Value *val_num(double d);
Value *val_str(const char *s);
Value *val_list(void);
Value *val_map(void);
Value *val_cfunc(CFunc fn, const char *name);
Value *val_copy(Value *v);
bool val_truthy(Value *v);
int  val_equal(Value *a, Value *b);
void map_set(Value *m, const char *k, Value *v);
Value *map_get(Value *m, const char *k);
void list_push(Value *l, Value *v);
char *val_to_string(Value *v);   /* malloc'd */
void val_free(Value *v);

/* ---------------- environment ---------------- */
struct Env { char **keys; Value **vals; int n, cap; Env *parent; };
Env *env_new(Env *parent);
Value *env_get(Env *e, const char *k);      /* NULL if missing */
Value *env_get_local(Env *e, const char *k);
void env_set(Env *e, const char *k, Value *v);          /* define/overwrite locally */
bool env_assign(Env *e, const char *k, Value *v);       /* update existing upvalue */

/* ---------------- package registry ---------------- */
/* dotted name -> Value (function or nested namespace map) */
void pkg_init(void);
void pkg_register_func(const char *dotted, Value *fn);
void pkg_register_ns(const char *root);       /* ensure root namespace exists */
Value *pkg_lookup(const char *dotted);        /* NULL if missing */
void pkg_add_import(const char *lib);         /* mark spl.<lib> imported */
bool pkg_is_imported(const char *lib);
Value *pkg_root(const char *root);            /* namespace map for root ident */

/* ---------------- interpreter ---------------- */
typedef struct { char msg[512]; int line; } SplError;
Value *interp_exec(Program *p, SplError *err);
Value *eval(Node *n, Env *env, SplError *err);

/* stdlib + builtins registration */
void stdlib_install(Env *g, SplError *err);

/* keyword / library / widget metadata used by the language server */
typedef struct { const char *name; const char *kind; const char *doc; } SplSymbolInfo;
const SplSymbolInfo *spl_lookup_symbol(const char *name);
const SplSymbolInfo *spl_lookup_ns(const char *name);   /* namespace-kind symbols only */
const SplSymbolInfo *spl_symbols(int *count);

/* list + df.* widget method dispatch (interp.c) */
Value *list_method_call(Value *list, const char *method, Value **args, int nargs, SplError *err);
Value *widget_method_call(Value *widget, const char *method, Value **args, int nargs, SplError *err);
extern Value *g_sys_args;   /* sys.args list, set by main */

/* error raise helper used by builtins */
extern SplError *g_err;
extern bool g_err_set;
void spl_raise(const char *fmt, ...);

#endif /* SPL_H */
