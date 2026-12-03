#ifndef SPL_AST_H
#define SPL_AST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SplAstNode SplAstNode;

typedef enum {
    /* Literals & primary */
    AST_INT,
    AST_FLOAT,
    AST_STRING,
    AST_BOOL,
    AST_NULL,
    AST_IDENT,
    AST_ARRAY,      /* [elem, ...] */
    AST_MAP,        /* {key: val, ...} */
    AST_LAMBDA,     /* (params) -> { body } or -> { body } or { body } */

    /* Expressions */
    AST_UNARY,      /* -x, !x */
    AST_BINARY,     /* a + b, a == b, a && b, etc. */
    AST_CALL,       /* callee(args...) */
    AST_MEMBER,     /* obj.prop */
    AST_INDEX,      /* obj[index] */
    AST_ASSIGN,     /* target = value, target += value, target -= value */

    /* Statements */
    AST_EXPR_STMT,  /* expr */
    AST_BLOCK,      /* { stmts... } */
    AST_VAR_DECL,   /* x = expr (or assignment at stmt level) */
    AST_FN_DECL,    /* df name(params) { body } */
    AST_IF,         /* if cond { then_branch } else { else_branch } */
    AST_WHILE,      /* while cond { body } */
    AST_FOR,        /* for var in iter { body } */
    AST_RETURN,     /* return expr? */
    AST_IMPORT,     /* import spl.lib to (pkg, file) */
    AST_ASSERT,     /* [[ expr ]] double-bracket guard/assert */
    AST_PROGRAM     /* top-level list of statements */
} SplAstKind;

typedef enum {
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD,
    OP_EQ, OP_NEQ, OP_LT, OP_LTE, OP_GT, OP_GTE,
    OP_AND, OP_OR,
    OP_NEG, OP_NOT,
    OP_ASSIGN, OP_ADD_ASSIGN, OP_SUB_ASSIGN
} SplOp;

typedef struct {
    char **items;
    size_t count;
    size_t capacity;
} SplStrList;

typedef struct {
    SplAstNode **items;
    size_t count;
    size_t capacity;
} SplNodeList;

typedef struct {
    SplAstNode **keys;
    SplAstNode **values;
    size_t count;
    size_t capacity;
} SplMapEntries;

struct SplAstNode {
    SplAstKind kind;
    int line;
    int col;

    union {
        int64_t int_val;
        double float_val;
        struct {
            char *data;
            size_t len;
        } str_val;
        bool bool_val;
        char *ident;

        SplNodeList list; /* AST_ARRAY, AST_BLOCK, AST_PROGRAM */
        SplMapEntries map; /* AST_MAP */

        struct {
            SplStrList params;
            SplAstNode *body; /* AST_BLOCK */
        } lambda;

        struct {
            SplOp op;
            SplAstNode *operand;
        } unary;

        struct {
            SplOp op;
            SplAstNode *left;
            SplAstNode *right;
        } binary;

        struct {
            SplAstNode *callee;
            SplNodeList args;
        } call;

        struct {
            SplAstNode *object;
            char *property;
        } member;

        struct {
            SplAstNode *object;
            SplAstNode *index;
        } index;

        struct {
            SplOp op; /* OP_ASSIGN, OP_ADD_ASSIGN, OP_SUB_ASSIGN */
            SplAstNode *target;
            SplAstNode *value;
        } assign;

        struct {
            SplAstNode *expr;
        } expr_stmt;

        struct {
            char *name;
            SplStrList params;
            SplAstNode *body; /* AST_BLOCK */
        } fn_decl;

        struct {
            SplAstNode *cond;
            SplAstNode *then_branch;
            SplAstNode *else_branch; /* NULL if no else */
        } if_stmt;

        struct {
            SplAstNode *cond;
            SplAstNode *body;
        } while_stmt;

        struct {
            char *var_name;
            SplAstNode *iterable;
            SplAstNode *body;
        } for_stmt;

        struct {
            SplAstNode *value; /* NULL if bare return */
        } ret;

        struct {
            char *lib_name;
            char *target_pkg;  /* NULL if no 'to (...)' */
            char *target_file; /* NULL if no second target */
        } import_stmt;

        struct {
            SplAstNode *cond;
        } assert_stmt;
    } as;
};

void spl_ast_free(SplAstNode *node);

#ifdef __cplusplus
}
#endif

#endif /* SPL_AST_H */
