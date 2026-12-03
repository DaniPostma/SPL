#ifndef SPL_VM_H
#define SPL_VM_H

#include "ast.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SplVM SplVM;
typedef struct SplEnv SplEnv;
typedef struct SplString SplString;
typedef struct SplList SplList;
typedef struct SplMap SplMap;
typedef struct SplFunction SplFunction;

typedef enum {
    VAL_NULL = 0,
    VAL_BOOL,
    VAL_INT,
    VAL_FLOAT,
    VAL_STRING,
    VAL_LIST,
    VAL_MAP,
    VAL_FN,
    VAL_NATIVE,
    VAL_PTR
} SplValType;

typedef struct SplValue SplValue;

typedef SplValue (*SplNativeFn)(SplVM *vm, int argc, SplValue *args);

struct SplValue {
    SplValType type;
    union {
        bool bool_val;
        int64_t int_val;
        double float_val;
        SplString *str_val;
        SplList *list_val;
        SplMap *map_val;
        SplFunction *fn_val;
        struct {
            SplNativeFn fn;
            const char *name;
        } native_val;
        void *ptr_val;
    } as;
};

struct SplString {
    size_t refcount;
    size_t len;
    char data[];
};

struct SplList {
    size_t refcount;
    size_t count;
    size_t capacity;
    SplValue *items;
};

typedef struct {
    char *key;
    SplValue value;
} SplMapEntry;

struct SplMap {
    size_t refcount;
    size_t count;
    size_t capacity;
    SplMapEntry *entries;
};

struct SplFunction {
    size_t refcount;
    char *name;
    SplStrList params;
    SplAstNode *body;
    SplEnv *closure;
};

/* Value constructors */
SplValue spl_val_null(void);
SplValue spl_val_bool(bool b);
SplValue spl_val_int(int64_t i);
SplValue spl_val_float(double f);
SplValue spl_val_string(const char *s, size_t len);
SplValue spl_val_cstr(const char *s);
SplValue spl_val_list(void);
SplValue spl_val_map(void);
SplValue spl_val_native(SplNativeFn fn, const char *name);
SplValue spl_val_ptr(void *ptr);

/* Reference counting */
SplValue spl_val_retain(SplValue v);
void spl_val_release(SplValue v);

/* Value utilities */
bool spl_val_is_truthy(SplValue v);
bool spl_val_equals(SplValue a, SplValue b);
char *spl_val_to_cstr(SplValue v); /* Caller must free() */
void spl_val_print(SplValue v);

/* List operations */
void spl_list_push(SplValue list, SplValue item);
SplValue spl_list_pop(SplValue list);
SplValue spl_list_get(SplValue list, size_t idx);
bool spl_list_set(SplValue list, size_t idx, SplValue item);
size_t spl_list_len(SplValue list);

/* Map operations */
void spl_map_set(SplValue map, const char *key, SplValue val);
SplValue spl_map_get(SplValue map, const char *key, bool *found);
bool spl_map_has(SplValue map, const char *key);
size_t spl_map_len(SplValue map);

/* VM lifecycle */
SplVM *spl_vm_new(void);
void spl_vm_free(SplVM *vm);

/* Globals & native bindings */
void spl_vm_set_global(SplVM *vm, const char *name, SplValue val);
SplValue spl_vm_get_global(SplVM *vm, const char *name, bool *found);
void spl_vm_register_native(SplVM *vm, const char *name, SplNativeFn fn);
void spl_vm_register_method(SplVM *vm, const char *module_name, const char *method_name, SplNativeFn fn);

/* Execution & callbacks */
SplValue spl_vm_call(SplVM *vm, SplValue callee, int argc, SplValue *args);
SplValue spl_run_ast(SplVM *vm, SplAstNode *ast);
int spl_eval_source(SplVM *vm, const char *source, SplValue *out_result);
int spl_eval_file(SplVM *vm, const char *path, SplValue *out_result);

/* Error handling */
bool spl_vm_had_error(SplVM *vm);
const char *spl_vm_error(SplVM *vm);
void spl_vm_clear_error(SplVM *vm);
void spl_vm_set_error(SplVM *vm, const char *fmt, ...);

#ifdef __cplusplus
}
#endif

#endif /* SPL_VM_H */
