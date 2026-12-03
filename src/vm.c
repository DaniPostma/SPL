#define _POSIX_C_SOURCE 200809L
#include "vm.h"
#include "parser.h"
#include "pkg.h"
#include "stdlib_spl.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* =========================================================================
 * Environment (lexical scope with refcounting for closures)
 * ========================================================================= */

typedef struct {
    char *name;
    SplValue value;
} SplEnvEntry;

struct SplEnv {
    size_t refcount;
    SplEnv *parent;
    SplEnvEntry *entries;
    size_t count;
    size_t capacity;
};

static SplEnv *env_new(SplEnv *parent) {
    SplEnv *env = calloc(1, sizeof(SplEnv));
    if (!env) return NULL;
    env->refcount = 1;
    env->parent = parent;
    if (parent) parent->refcount++;
    return env;
}

static SplEnv *env_retain(SplEnv *env) {
    if (env) env->refcount++;
    return env;
}

static void env_release(SplEnv *env) {
    while (env) {
        if (--env->refcount > 0) return;
        for (size_t i = 0; i < env->count; i++) {
            free(env->entries[i].name);
            spl_val_release(env->entries[i].value);
        }
        free(env->entries);
        SplEnv *parent = env->parent;
        free(env);
        env = parent;
    }
}

static bool env_get(SplEnv *env, const char *name, SplValue *out) {
    for (SplEnv *e = env; e != NULL; e = e->parent) {
        for (size_t i = 0; i < e->count; i++) {
            if (strcmp(e->entries[i].name, name) == 0) {
                if (out) *out = spl_val_retain(e->entries[i].value);
                return true;
            }
        }
    }
    return false;
}

static void env_define(SplEnv *env, const char *name, SplValue val) {
    for (size_t i = 0; i < env->count; i++) {
        if (strcmp(env->entries[i].name, name) == 0) {
            spl_val_retain(val);
            spl_val_release(env->entries[i].value);
            env->entries[i].value = val;
            return;
        }
    }
    if (env->count >= env->capacity) {
        size_t new_cap = env->capacity ? env->capacity * 2 : 8;
        SplEnvEntry *new_entries = realloc(env->entries, new_cap * sizeof(SplEnvEntry));
        if (!new_entries) return;
        env->entries = new_entries;
        env->capacity = new_cap;
    }
    env->entries[env->count].name = strdup(name);
    env->entries[env->count].value = spl_val_retain(val);
    env->count++;
}

static bool env_assign(SplEnv *env, const char *name, SplValue val) {
    for (SplEnv *e = env; e != NULL; e = e->parent) {
        for (size_t i = 0; i < e->count; i++) {
            if (strcmp(e->entries[i].name, name) == 0) {
                spl_val_retain(val);
                spl_val_release(e->entries[i].value);
                e->entries[i].value = val;
                return true;
            }
        }
    }
    /* If not found in any scope, define in current scope */
    env_define(env, name, val);
    return true;
}

/* =========================================================================
 * VM State
 * ========================================================================= */

struct SplVM {
    SplEnv *globals;
    bool had_error;
    char error_msg[1536];
    const char *current_file;
    const char *current_source;
    int current_line;
    int current_col;
    bool returning;
    SplValue return_val;

    /* Keep parsed ASTs alive for closures/callbacks */
    SplAstNode **owned_asts;
    size_t owned_ast_count;
    size_t owned_ast_cap;

    /* Package table for cross-file resolution */
    SplPkgTable pkg_table;
    char **loaded_files;
    size_t loaded_file_count;
    size_t loaded_file_cap;
};

/* =========================================================================
 * Value Constructors & Refcounting
 * ========================================================================= */

SplValue spl_val_null(void) {
    SplValue v;
    v.type = VAL_NULL;
    v.as.int_val = 0;
    return v;
}

SplValue spl_val_bool(bool b) {
    SplValue v;
    v.type = VAL_BOOL;
    v.as.bool_val = b;
    return v;
}

SplValue spl_val_int(int64_t i) {
    SplValue v;
    v.type = VAL_INT;
    v.as.int_val = i;
    return v;
}

SplValue spl_val_float(double f) {
    SplValue v;
    v.type = VAL_FLOAT;
    v.as.float_val = f;
    return v;
}

SplValue spl_val_string(const char *s, size_t len) {
    SplString *str = malloc(sizeof(SplString) + len + 1);
    if (!str) return spl_val_null();
    str->refcount = 1;
    str->len = len;
    if (s && len > 0) memcpy(str->data, s, len);
    str->data[len] = '\0';
    SplValue v;
    v.type = VAL_STRING;
    v.as.str_val = str;
    return v;
}

SplValue spl_val_cstr(const char *s) {
    if (!s) return spl_val_string("", 0);
    return spl_val_string(s, strlen(s));
}

SplValue spl_val_list(void) {
    SplList *list = calloc(1, sizeof(SplList));
    if (!list) return spl_val_null();
    list->refcount = 1;
    SplValue v;
    v.type = VAL_LIST;
    v.as.list_val = list;
    return v;
}

SplValue spl_val_map(void) {
    SplMap *map = calloc(1, sizeof(SplMap));
    if (!map) return spl_val_null();
    map->refcount = 1;
    SplValue v;
    v.type = VAL_MAP;
    v.as.map_val = map;
    return v;
}

SplValue spl_val_native(SplNativeFn fn, const char *name) {
    SplValue v;
    v.type = VAL_NATIVE;
    v.as.native_val.fn = fn;
    v.as.native_val.name = name;
    return v;
}

SplValue spl_val_ptr(void *ptr) {
    SplValue v;
    v.type = VAL_PTR;
    v.as.ptr_val = ptr;
    return v;
}

static SplValue spl_val_fn(const char *name, SplStrList params, SplAstNode *body, SplEnv *closure) {
    SplFunction *fn = calloc(1, sizeof(SplFunction));
    if (!fn) return spl_val_null();
    fn->refcount = 1;
    fn->name = name ? strdup(name) : NULL;
    fn->params = params;
    fn->body = body;
    fn->closure = env_retain(closure);
    SplValue v;
    v.type = VAL_FN;
    v.as.fn_val = fn;
    return v;
}

SplValue spl_val_retain(SplValue v) {
    switch (v.type) {
        case VAL_STRING:
            if (v.as.str_val) v.as.str_val->refcount++;
            break;
        case VAL_LIST:
            if (v.as.list_val) v.as.list_val->refcount++;
            break;
        case VAL_MAP:
            if (v.as.map_val) v.as.map_val->refcount++;
            break;
        case VAL_FN:
            if (v.as.fn_val) v.as.fn_val->refcount++;
            break;
        default:
            break;
    }
    return v;
}

void spl_val_release(SplValue v) {
    switch (v.type) {
        case VAL_STRING:
            if (v.as.str_val && --v.as.str_val->refcount == 0) {
                free(v.as.str_val);
            }
            break;
        case VAL_LIST:
            if (v.as.list_val && --v.as.list_val->refcount == 0) {
                SplList *l = v.as.list_val;
                for (size_t i = 0; i < l->count; i++) {
                    spl_val_release(l->items[i]);
                }
                free(l->items);
                free(l);
            }
            break;
        case VAL_MAP:
            if (v.as.map_val && --v.as.map_val->refcount == 0) {
                SplMap *m = v.as.map_val;
                for (size_t i = 0; i < m->count; i++) {
                    free(m->entries[i].key);
                    spl_val_release(m->entries[i].value);
                }
                free(m->entries);
                free(m);
            }
            break;
        case VAL_FN:
            if (v.as.fn_val && --v.as.fn_val->refcount == 0) {
                SplFunction *f = v.as.fn_val;
                free(f->name);
                env_release(f->closure);
                free(f);
            }
            break;
        default:
            break;
    }
}

/* =========================================================================
 * Value Utilities
 * ========================================================================= */

bool spl_val_is_truthy(SplValue v) {
    switch (v.type) {
        case VAL_NULL: return false;
        case VAL_BOOL: return v.as.bool_val;
        case VAL_INT: return v.as.int_val != 0;
        case VAL_FLOAT: return v.as.float_val != 0.0;
        case VAL_STRING: return v.as.str_val && v.as.str_val->len > 0;
        case VAL_LIST: return v.as.list_val && v.as.list_val->count > 0;
        case VAL_MAP: return v.as.map_val && v.as.map_val->count > 0;
        case VAL_FN:
        case VAL_NATIVE:
        case VAL_PTR:
            return true;
    }
    return false;
}

bool spl_val_equals(SplValue a, SplValue b) {
    if (a.type == VAL_INT && b.type == VAL_FLOAT) {
        return (double)a.as.int_val == b.as.float_val;
    }
    if (a.type == VAL_FLOAT && b.type == VAL_INT) {
        return a.as.float_val == (double)b.as.int_val;
    }
    if (a.type != b.type) return false;
    switch (a.type) {
        case VAL_NULL: return true;
        case VAL_BOOL: return a.as.bool_val == b.as.bool_val;
        case VAL_INT: return a.as.int_val == b.as.int_val;
        case VAL_FLOAT: return a.as.float_val == b.as.float_val;
        case VAL_STRING:
            return a.as.str_val->len == b.as.str_val->len &&
                   memcmp(a.as.str_val->data, b.as.str_val->data, a.as.str_val->len) == 0;
        case VAL_LIST: return a.as.list_val == b.as.list_val;
        case VAL_MAP: return a.as.map_val == b.as.map_val;
        case VAL_FN: return a.as.fn_val == b.as.fn_val;
        case VAL_NATIVE: return a.as.native_val.fn == b.as.native_val.fn;
        case VAL_PTR: return a.as.ptr_val == b.as.ptr_val;
    }
    return false;
}

char *spl_val_to_cstr(SplValue v) {
    char buf[128];
    switch (v.type) {
        case VAL_NULL:
            return strdup("null");
        case VAL_BOOL:
            return strdup(v.as.bool_val ? "true" : "false");
        case VAL_INT:
            snprintf(buf, sizeof(buf), "%lld", (long long)v.as.int_val);
            return strdup(buf);
        case VAL_FLOAT:
            snprintf(buf, sizeof(buf), "%g", v.as.float_val);
            return strdup(buf);
        case VAL_STRING:
            return strdup(v.as.str_val ? v.as.str_val->data : "");
        case VAL_LIST: {
            size_t cap = 64, len = 0;
            char *out = malloc(cap);
            if (!out) return strdup("[]");
            out[len++] = '[';
            SplList *l = v.as.list_val;
            for (size_t i = 0; l && i < l->count; i++) {
                if (i > 0) {
                    if (len + 2 >= cap) { cap *= 2; out = realloc(out, cap); }
                    out[len++] = ',';
                    out[len++] = ' ';
                }
                char *item_s = spl_val_to_cstr(l->items[i]);
                size_t ilen = strlen(item_s);
                while (len + ilen + 4 >= cap) { cap *= 2; out = realloc(out, cap); }
                memcpy(out + len, item_s, ilen);
                len += ilen;
                free(item_s);
            }
            out[len++] = ']';
            out[len] = '\0';
            return out;
        }
        case VAL_MAP: {
            size_t cap = 64, len = 0;
            char *out = malloc(cap);
            if (!out) return strdup("{}");
            out[len++] = '{';
            SplMap *m = v.as.map_val;
            for (size_t i = 0; m && i < m->count; i++) {
                if (i > 0) {
                    if (len + 2 >= cap) { cap *= 2; out = realloc(out, cap); }
                    out[len++] = ',';
                    out[len++] = ' ';
                }
                size_t klen = strlen(m->entries[i].key);
                char *vs = spl_val_to_cstr(m->entries[i].value);
                size_t vlen = strlen(vs);
                while (len + klen + vlen + 6 >= cap) { cap *= 2; out = realloc(out, cap); }
                memcpy(out + len, m->entries[i].key, klen);
                len += klen;
                out[len++] = ':';
                out[len++] = ' ';
                memcpy(out + len, vs, vlen);
                len += vlen;
                free(vs);
            }
            out[len++] = '}';
            out[len] = '\0';
            return out;
        }
        case VAL_FN:
            snprintf(buf, sizeof(buf), "<fn %s>",
                     (v.as.fn_val && v.as.fn_val->name) ? v.as.fn_val->name : "lambda");
            return strdup(buf);
        case VAL_NATIVE:
            snprintf(buf, sizeof(buf), "<native %s>",
                     v.as.native_val.name ? v.as.native_val.name : "fn");
            return strdup(buf);
        case VAL_PTR:
            snprintf(buf, sizeof(buf), "<ptr %p>", v.as.ptr_val);
            return strdup(buf);
    }
    return strdup("null");
}

void spl_val_print(SplValue v) {
    char *s = spl_val_to_cstr(v);
    fputs(s, stdout);
    free(s);
}

/* =========================================================================
 * List & Map Operations
 * ========================================================================= */

void spl_list_push(SplValue list, SplValue item) {
    if (list.type != VAL_LIST || !list.as.list_val) return;
    SplList *l = list.as.list_val;
    if (l->count >= l->capacity) {
        size_t new_cap = l->capacity ? l->capacity * 2 : 8;
        SplValue *new_items = realloc(l->items, new_cap * sizeof(SplValue));
        if (!new_items) return;
        l->items = new_items;
        l->capacity = new_cap;
    }
    l->items[l->count++] = spl_val_retain(item);
}

SplValue spl_list_pop(SplValue list) {
    if (list.type != VAL_LIST || !list.as.list_val || list.as.list_val->count == 0) {
        return spl_val_null();
    }
    SplList *l = list.as.list_val;
    return l->items[--l->count]; /* transfers ownership */
}

SplValue spl_list_get(SplValue list, size_t idx) {
    if (list.type != VAL_LIST || !list.as.list_val) return spl_val_null();
    SplList *l = list.as.list_val;
    if (idx >= l->count) return spl_val_null();
    return spl_val_retain(l->items[idx]);
}

bool spl_list_set(SplValue list, size_t idx, SplValue item) {
    if (list.type != VAL_LIST || !list.as.list_val) return false;
    SplList *l = list.as.list_val;
    if (idx >= l->count) return false;
    spl_val_retain(item);
    spl_val_release(l->items[idx]);
    l->items[idx] = item;
    return true;
}

size_t spl_list_len(SplValue list) {
    if (list.type != VAL_LIST || !list.as.list_val) return 0;
    return list.as.list_val->count;
}

void spl_map_set(SplValue map, const char *key, SplValue val) {
    if (map.type != VAL_MAP || !map.as.map_val || !key) return;
    SplMap *m = map.as.map_val;
    for (size_t i = 0; i < m->count; i++) {
        if (strcmp(m->entries[i].key, key) == 0) {
            spl_val_retain(val);
            spl_val_release(m->entries[i].value);
            m->entries[i].value = val;
            return;
        }
    }
    if (m->count >= m->capacity) {
        size_t new_cap = m->capacity ? m->capacity * 2 : 8;
        SplMapEntry *new_entries = realloc(m->entries, new_cap * sizeof(SplMapEntry));
        if (!new_entries) return;
        m->entries = new_entries;
        m->capacity = new_cap;
    }
    m->entries[m->count].key = strdup(key);
    m->entries[m->count].value = spl_val_retain(val);
    m->count++;
}

SplValue spl_map_get(SplValue map, const char *key, bool *found) {
    if (map.type != VAL_MAP || !map.as.map_val || !key) {
        if (found) *found = false;
        return spl_val_null();
    }
    SplMap *m = map.as.map_val;
    for (size_t i = 0; i < m->count; i++) {
        if (strcmp(m->entries[i].key, key) == 0) {
            if (found) *found = true;
            return spl_val_retain(m->entries[i].value);
        }
    }
    if (found) *found = false;
    return spl_val_null();
}

bool spl_map_has(SplValue map, const char *key) {
    bool found = false;
    SplValue v = spl_map_get(map, key, &found);
    spl_val_release(v);
    return found;
}

size_t spl_map_len(SplValue map) {
    if (map.type != VAL_MAP || !map.as.map_val) return 0;
    return map.as.map_val->count;
}

/* =========================================================================
 * VM Lifecycle & Error Handling
 * ========================================================================= */

SplVM *spl_vm_new(void) {
    SplVM *vm = calloc(1, sizeof(SplVM));
    if (!vm) return NULL;
    vm->globals = env_new(NULL);
    vm->return_val = spl_val_null();
    spl_pkg_table_init(&vm->pkg_table);
    return vm;
}

void spl_vm_free(SplVM *vm) {
    if (!vm) return;
    spl_val_release(vm->return_val);
    env_release(vm->globals);
    for (size_t i = 0; i < vm->owned_ast_count; i++) {
        spl_ast_free(vm->owned_asts[i]);
    }
    free(vm->owned_asts);
    for (size_t i = 0; i < vm->loaded_file_count; i++) {
        free(vm->loaded_files[i]);
    }
    free(vm->loaded_files);
    spl_pkg_table_free(&vm->pkg_table);
    free(vm);
}

bool spl_vm_had_error(SplVM *vm) {
    return vm ? vm->had_error : false;
}

const char *spl_vm_error(SplVM *vm) {
    return vm ? vm->error_msg : "";
}

void spl_vm_clear_error(SplVM *vm) {
    if (!vm) return;
    vm->had_error = false;
    vm->error_msg[0] = '\0';
}

void spl_vm_set_error(SplVM *vm, const char *fmt, ...) {
    if (!vm || vm->had_error) return;
    vm->had_error = true;
    char raw[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(raw, sizeof(raw), fmt, args);
    va_end(args);

    const char *help = "check the expression and types at this location";
    if (strstr(raw, "Undefined variable")) {
        help = "define it first (e.g. x = 10) or import a baked-in library with {spl.<lib> { import }}";
    } else if (strstr(raw, "Unknown SPL library")) {
        help = "available libraries: backgrounds, animations, icons, audio, net, storage, crypto, charts";
    } else if (strstr(raw, "Guard assertion failed")) {
        help = "ensure the condition inside [[ ... ]] evaluates to true";
    } else if (strstr(raw, "Division by zero") || strstr(raw, "Modulo by zero")) {
        help = "guard the divisor with a [[ divisor != 0 ]] check";
    } else if (strstr(raw, "non-function")) {
        help = "check that the callee is a function (df) or native method";
    }

    char loc[256] = "";
    if (vm->current_file) {
        if (vm->current_line > 0) {
            snprintf(loc, sizeof(loc), "\n  \033[1;34m-->\033[0m %s:%d:%d",
                     vm->current_file, vm->current_line, vm->current_col > 0 ? vm->current_col : 1);
        } else {
            snprintf(loc, sizeof(loc), "\n  \033[1;34m-->\033[0m %s", vm->current_file);
        }
    }

    char snippet[512] = "";
    if (vm->current_source && vm->current_line > 0) {
        const char *p = vm->current_source;
        int cur = 1;
        while (*p && cur < vm->current_line) {
            if (*p == '\n') cur++;
            p++;
        }
        const char *eol = strchr(p, '\n');
        size_t slen = eol ? (size_t)(eol - p) : strlen(p);
        if (slen > 120) slen = 120;
        int col = vm->current_col > 0 ? vm->current_col : 1;
        if (col > (int)slen + 1) col = (int)slen + 1;
        char pad[128];
        int plen = col - 1;
        if (plen > 120) plen = 120;
        memset(pad, ' ', (size_t)plen);
        pad[plen] = '\0';
        snprintf(snippet, sizeof(snippet),
                 "\n   \033[1;34m|\033[0m\n\033[1;34m%3d |\033[0m %.*s\n   \033[1;34m|\033[0m %s\033[1;31m^\033[0m",
                 vm->current_line, (int)slen, p, pad);
    }

    snprintf(vm->error_msg, sizeof(vm->error_msg),
             "\033[1;31merror\033[0m: %s%s%s\n  \033[1;36mhelp\033[0m: %s",
             raw, loc, snippet, help);
}

void spl_vm_set_global(SplVM *vm, const char *name, SplValue val) {
    if (!vm || !name) return;
    env_define(vm->globals, name, val);
}

SplValue spl_vm_get_global(SplVM *vm, const char *name, bool *found) {
    if (!vm || !name) {
        if (found) *found = false;
        return spl_val_null();
    }
    SplValue out = spl_val_null();
    bool ok = env_get(vm->globals, name, &out);
    if (found) *found = ok;
    return out;
}

void spl_vm_register_native(SplVM *vm, const char *name, SplNativeFn fn) {
    SplValue v = spl_val_native(fn, name);
    spl_vm_set_global(vm, name, v);
    spl_val_release(v);
}

void spl_vm_register_method(SplVM *vm, const char *module_name, const char *method_name, SplNativeFn fn) {
    if (!vm || !module_name || !method_name) return;
    bool found = false;
    SplValue mod = spl_vm_get_global(vm, module_name, &found);
    if (!found || mod.type != VAL_MAP) {
        spl_val_release(mod);
        mod = spl_val_map();
        spl_vm_set_global(vm, module_name, mod);
    }
    SplValue mfn = spl_val_native(fn, method_name);
    spl_map_set(mod, method_name, mfn);
    spl_val_release(mfn);
    if (strcmp(module_name, "df") == 0) {
        spl_vm_set_global(vm, "spl", mod);
    }
    spl_val_release(mod);
}

/* =========================================================================
 * Evaluator
 * ========================================================================= */

static SplValue eval_node(SplVM *vm, SplEnv *env, SplAstNode *node);

static SplValue eval_binary_arith(SplVM *vm, SplOp op, SplValue l, SplValue r) {
    if (op == OP_ADD && (l.type == VAL_STRING || r.type == VAL_STRING)) {
        char *ls = spl_val_to_cstr(l);
        char *rs = spl_val_to_cstr(r);
        size_t llen = strlen(ls), rlen = strlen(rs);
        char *buf = malloc(llen + rlen + 1);
        memcpy(buf, ls, llen);
        memcpy(buf + llen, rs, rlen);
        buf[llen + rlen] = '\0';
        SplValue res = spl_val_string(buf, llen + rlen);
        free(buf);
        free(ls);
        free(rs);
        return res;
    }

    if (l.type == VAL_INT && r.type == VAL_INT) {
        int64_t a = l.as.int_val, b = r.as.int_val;
        switch (op) {
            case OP_ADD: return spl_val_int(a + b);
            case OP_SUB: return spl_val_int(a - b);
            case OP_MUL: return spl_val_int(a * b);
            case OP_DIV:
                if (b == 0) { spl_vm_set_error(vm, "Division by zero"); return spl_val_null(); }
                return spl_val_int(a / b);
            case OP_MOD:
                if (b == 0) { spl_vm_set_error(vm, "Modulo by zero"); return spl_val_null(); }
                return spl_val_int(a % b);
            case OP_LT:  return spl_val_bool(a < b);
            case OP_LTE: return spl_val_bool(a <= b);
            case OP_GT:  return spl_val_bool(a > b);
            case OP_GTE: return spl_val_bool(a >= b);
            default: break;
        }
    }

    if ((l.type == VAL_INT || l.type == VAL_FLOAT) &&
        (r.type == VAL_INT || r.type == VAL_FLOAT)) {
        double a = (l.type == VAL_INT) ? (double)l.as.int_val : l.as.float_val;
        double b = (r.type == VAL_INT) ? (double)r.as.int_val : r.as.float_val;
        switch (op) {
            case OP_ADD: return spl_val_float(a + b);
            case OP_SUB: return spl_val_float(a - b);
            case OP_MUL: return spl_val_float(a * b);
            case OP_DIV:
                if (b == 0.0) { spl_vm_set_error(vm, "Division by zero"); return spl_val_null(); }
                return spl_val_float(a / b);
            case OP_MOD:
                if (b == 0.0) { spl_vm_set_error(vm, "Modulo by zero"); return spl_val_null(); }
                return spl_val_float(fmod(a, b));
            case OP_LT:  return spl_val_bool(a < b);
            case OP_LTE: return spl_val_bool(a <= b);
            case OP_GT:  return spl_val_bool(a > b);
            case OP_GTE: return spl_val_bool(a >= b);
            default: break;
        }
    }

    if (l.type == VAL_STRING && r.type == VAL_STRING) {
        int cmp = strcmp(l.as.str_val->data, r.as.str_val->data);
        switch (op) {
            case OP_LT:  return spl_val_bool(cmp < 0);
            case OP_LTE: return spl_val_bool(cmp <= 0);
            case OP_GT:  return spl_val_bool(cmp > 0);
            case OP_GTE: return spl_val_bool(cmp >= 0);
            default: break;
        }
    }

    spl_vm_set_error(vm, "Invalid operands for binary operator");
    return spl_val_null();
}

SplValue spl_vm_call(SplVM *vm, SplValue callee, int argc, SplValue *args) {
    if (!vm || vm->had_error) return spl_val_null();

    if (callee.type == VAL_NATIVE) {
        return callee.as.native_val.fn(vm, argc, args);
    }

    if (callee.type == VAL_FN && callee.as.fn_val) {
        SplFunction *fn = callee.as.fn_val;
        SplEnv *call_env = env_new(fn->closure);
        for (size_t i = 0; i < fn->params.count; i++) {
            SplValue arg = ((int)i < argc) ? args[i] : spl_val_null();
            env_define(call_env, fn->params.items[i], arg);
        }

        bool prev_returning = vm->returning;
        SplValue prev_ret = vm->return_val;
        vm->returning = false;
        vm->return_val = spl_val_null();

        SplValue body_res = eval_node(vm, call_env, fn->body);
        SplValue result;
        if (vm->returning) {
            result = vm->return_val;
            vm->return_val = spl_val_null();
            spl_val_release(body_res);
        } else {
            result = body_res;
        }

        vm->returning = prev_returning;
        spl_val_release(vm->return_val);
        vm->return_val = prev_ret;

        env_release(call_env);
        return result;
    }

    spl_vm_set_error(vm, "Attempted to call a non-function value");
    return spl_val_null();
}

static SplValue eval_block(SplVM *vm, SplEnv *env, SplNodeList *list, bool new_scope) {
    SplEnv *scope = new_scope ? env_new(env) : env_retain(env);
    SplValue last = spl_val_null();
    for (size_t i = 0; i < list->count; i++) {
        if (vm->had_error || vm->returning) break;
        spl_val_release(last);
        last = eval_node(vm, scope, list->items[i]);
    }
    env_release(scope);
    return last;
}

static SplValue eval_node(SplVM *vm, SplEnv *env, SplAstNode *node) {
    if (!node || vm->had_error) return spl_val_null();
    if (node->line > 0) {
        vm->current_line = node->line;
        vm->current_col = node->col;
    }

    switch (node->kind) {
        case AST_INT:
            return spl_val_int(node->as.int_val);
        case AST_FLOAT:
            return spl_val_float(node->as.float_val);
        case AST_STRING:
            return spl_val_string(node->as.str_val.data, node->as.str_val.len);
        case AST_BOOL:
            return spl_val_bool(node->as.bool_val);
        case AST_NULL:
            return spl_val_null();

        case AST_IDENT: {
            SplValue out = spl_val_null();
            if (!env_get(env, node->as.ident, &out)) {
                spl_vm_set_error(vm, "Undefined variable '%s' at line %d",
                                 node->as.ident, node->line);
                return spl_val_null();
            }
            return out;
        }

        case AST_ARRAY: {
            SplValue list = spl_val_list();
            for (size_t i = 0; i < node->as.list.count; i++) {
                SplValue item = eval_node(vm, env, node->as.list.items[i]);
                if (vm->had_error) { spl_val_release(item); spl_val_release(list); return spl_val_null(); }
                spl_list_push(list, item);
                spl_val_release(item);
            }
            return list;
        }

        case AST_MAP: {
            SplValue map = spl_val_map();
            for (size_t i = 0; i < node->as.map.count; i++) {
                SplValue k = eval_node(vm, env, node->as.map.keys[i]);
                SplValue v = eval_node(vm, env, node->as.map.values[i]);
                if (vm->had_error) {
                    spl_val_release(k);
                    spl_val_release(v);
                    spl_val_release(map);
                    return spl_val_null();
                }
                char *ks = spl_val_to_cstr(k);
                spl_map_set(map, ks, v);
                free(ks);
                spl_val_release(k);
                spl_val_release(v);
            }
            return map;
        }

        case AST_LAMBDA:
            return spl_val_fn(NULL, node->as.lambda.params, node->as.lambda.body, env);

        case AST_UNARY: {
            SplValue operand = eval_node(vm, env, node->as.unary.operand);
            if (vm->had_error) { spl_val_release(operand); return spl_val_null(); }
            SplValue res = spl_val_null();
            if (node->as.unary.op == OP_NEG) {
                if (operand.type == VAL_INT) res = spl_val_int(-operand.as.int_val);
                else if (operand.type == VAL_FLOAT) res = spl_val_float(-operand.as.float_val);
                else spl_vm_set_error(vm, "Unary '-' requires a number");
            } else if (node->as.unary.op == OP_NOT) {
                res = spl_val_bool(!spl_val_is_truthy(operand));
            }
            spl_val_release(operand);
            return res;
        }

        case AST_BINARY: {
            if (node->as.binary.op == OP_AND) {
                SplValue l = eval_node(vm, env, node->as.binary.left);
                if (vm->had_error || !spl_val_is_truthy(l)) return l;
                spl_val_release(l);
                return eval_node(vm, env, node->as.binary.right);
            }
            if (node->as.binary.op == OP_OR) {
                SplValue l = eval_node(vm, env, node->as.binary.left);
                if (vm->had_error || spl_val_is_truthy(l)) return l;
                spl_val_release(l);
                return eval_node(vm, env, node->as.binary.right);
            }

            SplValue l = eval_node(vm, env, node->as.binary.left);
            if (vm->had_error) { spl_val_release(l); return spl_val_null(); }
            SplValue r = eval_node(vm, env, node->as.binary.right);
            if (vm->had_error) { spl_val_release(l); spl_val_release(r); return spl_val_null(); }

            SplValue res;
            if (node->as.binary.op == OP_EQ) {
                res = spl_val_bool(spl_val_equals(l, r));
            } else if (node->as.binary.op == OP_NEQ) {
                res = spl_val_bool(!spl_val_equals(l, r));
            } else {
                res = eval_binary_arith(vm, node->as.binary.op, l, r);
            }
            spl_val_release(l);
            spl_val_release(r);
            return res;
        }

        case AST_CALL: {
            SplValue callee = eval_node(vm, env, node->as.call.callee);
            if (vm->had_error) { spl_val_release(callee); return spl_val_null(); }

            int argc = (int)node->as.call.args.count;
            SplValue *args = argc > 0 ? malloc((size_t)argc * sizeof(SplValue)) : NULL;
            for (int i = 0; i < argc; i++) {
                args[i] = eval_node(vm, env, node->as.call.args.items[i]);
                if (vm->had_error) {
                    for (int j = 0; j <= i; j++) spl_val_release(args[j]);
                    free(args);
                    spl_val_release(callee);
                    return spl_val_null();
                }
            }

            SplValue res = spl_vm_call(vm, callee, argc, args);
            for (int i = 0; i < argc; i++) spl_val_release(args[i]);
            free(args);
            spl_val_release(callee);
            return res;
        }

        case AST_MEMBER: {
            SplValue obj = eval_node(vm, env, node->as.member.object);
            if (vm->had_error) { spl_val_release(obj); return spl_val_null(); }
            SplValue res = spl_val_null();
            if (obj.type == VAL_MAP) {
                bool found = false;
                res = spl_map_get(obj, node->as.member.property, &found);
            } else if (obj.type == VAL_LIST &&
                       (strcmp(node->as.member.property, "len") == 0 ||
                        strcmp(node->as.member.property, "length") == 0)) {
                res = spl_val_int((int64_t)spl_list_len(obj));
            } else if (obj.type == VAL_STRING &&
                       (strcmp(node->as.member.property, "len") == 0 ||
                        strcmp(node->as.member.property, "length") == 0)) {
                res = spl_val_int((int64_t)(obj.as.str_val ? obj.as.str_val->len : 0));
            } else {
                spl_vm_set_error(vm, "Cannot access property '%s' on non-map",
                                 node->as.member.property);
            }
            spl_val_release(obj);
            return res;
        }

        case AST_INDEX: {
            SplValue obj = eval_node(vm, env, node->as.index.object);
            SplValue idx = eval_node(vm, env, node->as.index.index);
            if (vm->had_error) {
                spl_val_release(obj);
                spl_val_release(idx);
                return spl_val_null();
            }
            SplValue res = spl_val_null();
            if (obj.type == VAL_LIST && idx.type == VAL_INT) {
                int64_t i = idx.as.int_val;
                if (i >= 0 && (size_t)i < spl_list_len(obj)) {
                    res = spl_list_get(obj, (size_t)i);
                }
            } else if (obj.type == VAL_MAP) {
                char *ks = spl_val_to_cstr(idx);
                res = spl_map_get(obj, ks, NULL);
                free(ks);
            } else if (obj.type == VAL_STRING && idx.type == VAL_INT) {
                int64_t i = idx.as.int_val;
                if (obj.as.str_val && i >= 0 && (size_t)i < obj.as.str_val->len) {
                    res = spl_val_string(&obj.as.str_val->data[i], 1);
                }
            } else {
                spl_vm_set_error(vm, "Invalid index operation");
            }
            spl_val_release(obj);
            spl_val_release(idx);
            return res;
        }

        case AST_ASSIGN: {
            SplValue rhs = eval_node(vm, env, node->as.assign.value);
            if (vm->had_error) { spl_val_release(rhs); return spl_val_null(); }
            SplAstNode *target = node->as.assign.target;
            SplOp op = node->as.assign.op;

            if (target->kind == AST_IDENT) {
                if (op != OP_ASSIGN) {
                    SplValue cur = spl_val_null();
                    env_get(env, target->as.ident, &cur);
                    SplValue combined = eval_binary_arith(
                        vm, op == OP_ADD_ASSIGN ? OP_ADD : OP_SUB, cur, rhs);
                    spl_val_release(cur);
                    spl_val_release(rhs);
                    rhs = combined;
                }
                env_assign(env, target->as.ident, rhs);
                return rhs;
            }

            if (target->kind == AST_MEMBER) {
                SplValue obj = eval_node(vm, env, target->as.member.object);
                if (obj.type == VAL_MAP) {
                    if (op != OP_ASSIGN) {
                        SplValue cur = spl_map_get(obj, target->as.member.property, NULL);
                        SplValue combined = eval_binary_arith(
                            vm, op == OP_ADD_ASSIGN ? OP_ADD : OP_SUB, cur, rhs);
                        spl_val_release(cur);
                        spl_val_release(rhs);
                        rhs = combined;
                    }
                    spl_map_set(obj, target->as.member.property, rhs);
                } else {
                    spl_vm_set_error(vm, "Cannot assign property on non-map");
                }
                spl_val_release(obj);
                return rhs;
            }

            if (target->kind == AST_INDEX) {
                SplValue obj = eval_node(vm, env, target->as.index.object);
                SplValue idx = eval_node(vm, env, target->as.index.index);
                if (obj.type == VAL_LIST && idx.type == VAL_INT && idx.as.int_val >= 0) {
                    size_t i = (size_t)idx.as.int_val;
                    if (op != OP_ASSIGN) {
                        SplValue cur = spl_list_get(obj, i);
                        SplValue combined = eval_binary_arith(
                            vm, op == OP_ADD_ASSIGN ? OP_ADD : OP_SUB, cur, rhs);
                        spl_val_release(cur);
                        spl_val_release(rhs);
                        rhs = combined;
                    }
                    spl_list_set(obj, i, rhs);
                } else if (obj.type == VAL_MAP) {
                    char *ks = spl_val_to_cstr(idx);
                    if (op != OP_ASSIGN) {
                        SplValue cur = spl_map_get(obj, ks, NULL);
                        SplValue combined = eval_binary_arith(
                            vm, op == OP_ADD_ASSIGN ? OP_ADD : OP_SUB, cur, rhs);
                        spl_val_release(cur);
                        spl_val_release(rhs);
                        rhs = combined;
                    }
                    spl_map_set(obj, ks, rhs);
                    free(ks);
                } else {
                    spl_vm_set_error(vm, "Invalid index assignment");
                }
                spl_val_release(obj);
                spl_val_release(idx);
                return rhs;
            }

            spl_vm_set_error(vm, "Invalid assignment target");
            spl_val_release(rhs);
            return spl_val_null();
        }

        case AST_EXPR_STMT:
            return eval_node(vm, env, node->as.expr_stmt.expr);

        case AST_VAR_DECL:
            return eval_node(vm, env, node->as.expr_stmt.expr);

        case AST_BLOCK:
            return eval_block(vm, env, &node->as.list, true);

        case AST_PROGRAM:
            return eval_block(vm, env, &node->as.list, false);

        case AST_FN_DECL: {
            SplValue fn = spl_val_fn(node->as.fn_decl.name,
                                     node->as.fn_decl.params,
                                     node->as.fn_decl.body,
                                     env);
            env_define(env, node->as.fn_decl.name, fn);
            return fn;
        }

        case AST_IF: {
            SplValue cond = eval_node(vm, env, node->as.if_stmt.cond);
            if (vm->had_error) { spl_val_release(cond); return spl_val_null(); }
            bool truthy = spl_val_is_truthy(cond);
            spl_val_release(cond);
            if (truthy) {
                return eval_node(vm, env, node->as.if_stmt.then_branch);
            } else if (node->as.if_stmt.else_branch) {
                return eval_node(vm, env, node->as.if_stmt.else_branch);
            }
            return spl_val_null();
        }

        case AST_WHILE: {
            SplValue last = spl_val_null();
            while (!vm->had_error && !vm->returning) {
                SplValue cond = eval_node(vm, env, node->as.while_stmt.cond);
                if (vm->had_error) { spl_val_release(cond); break; }
                bool truthy = spl_val_is_truthy(cond);
                spl_val_release(cond);
                if (!truthy) break;
                spl_val_release(last);
                last = eval_node(vm, env, node->as.while_stmt.body);
            }
            return last;
        }

        case AST_FOR: {
            SplValue iter = eval_node(vm, env, node->as.for_stmt.iterable);
            if (vm->had_error) { spl_val_release(iter); return spl_val_null(); }
            SplEnv *loop_env = env_new(env);
            SplValue last = spl_val_null();

            if (iter.type == VAL_LIST && iter.as.list_val) {
                SplList *l = iter.as.list_val;
                for (size_t i = 0; i < l->count && !vm->had_error && !vm->returning; i++) {
                    env_define(loop_env, node->as.for_stmt.var_name, l->items[i]);
                    spl_val_release(last);
                    last = eval_node(vm, loop_env, node->as.for_stmt.body);
                }
            } else if (iter.type == VAL_MAP && iter.as.map_val) {
                SplMap *m = iter.as.map_val;
                for (size_t i = 0; i < m->count && !vm->had_error && !vm->returning; i++) {
                    SplValue k = spl_val_cstr(m->entries[i].key);
                    env_define(loop_env, node->as.for_stmt.var_name, k);
                    spl_val_release(k);
                    spl_val_release(last);
                    last = eval_node(vm, loop_env, node->as.for_stmt.body);
                }
            } else if (iter.type == VAL_STRING && iter.as.str_val) {
                SplString *s = iter.as.str_val;
                for (size_t i = 0; i < s->len && !vm->had_error && !vm->returning; i++) {
                    SplValue ch = spl_val_string(&s->data[i], 1);
                    env_define(loop_env, node->as.for_stmt.var_name, ch);
                    spl_val_release(ch);
                    spl_val_release(last);
                    last = eval_node(vm, loop_env, node->as.for_stmt.body);
                }
            } else {
                spl_vm_set_error(vm, "for-in requires a list, map, or string");
            }

            env_release(loop_env);
            spl_val_release(iter);
            return last;
        }

        case AST_RETURN: {
            SplValue val = node->as.ret.value
                ? eval_node(vm, env, node->as.ret.value)
                : spl_val_null();
            if (!vm->had_error) {
                spl_val_release(vm->return_val);
                vm->return_val = spl_val_retain(val);
                vm->returning = true;
            }
            return val;
        }

        case AST_IMPORT: {
            if (!node->as.import_stmt.target_pkg || !*node->as.import_stmt.target_pkg ||
                !node->as.import_stmt.target_file || !*node->as.import_stmt.target_file) {
                spl_vm_set_error(vm, "import requires both package and filename at line %d",
                                 node->line);
                return spl_val_null();
            }
            if (spl_stdlib_import(vm, node->as.import_stmt.lib_name) != 0) {
                spl_vm_set_error(vm, "Unknown SPL library '%s' at line %d",
                                 node->as.import_stmt.lib_name ? node->as.import_stmt.lib_name : "",
                                 node->line);
            }
            return spl_val_null();
        }

        case AST_ASSERT: {
            SplValue cond = eval_node(vm, env, node->as.assert_stmt.cond);
            if (vm->had_error) { spl_val_release(cond); return spl_val_null(); }
            bool ok = spl_val_is_truthy(cond);
            spl_val_release(cond);
            if (!ok) {
                spl_vm_set_error(vm, "Guard assertion failed: [[ ... ]] at line %d", node->line);
                return spl_val_null();
            }
            return spl_val_bool(true);
        }
    }

    return spl_val_null();
}

SplValue spl_run_ast(SplVM *vm, SplAstNode *ast) {
    if (!vm || !ast) return spl_val_null();
    return eval_node(vm, vm->globals, ast);
}

int spl_eval_source(SplVM *vm, const char *source, SplValue *out_result) {
    if (!vm || !source) return 1;
    spl_vm_clear_error(vm);
    const char *prev_source = vm->current_source;
    vm->current_source = source;
    vm->current_line = 0;
    vm->current_col = 0;

    SplParseResult pres;
    SplAstNode *ast = spl_parse_with_file(source, vm->current_file ? vm->current_file : "<spl>", &pres);
    if (!ast || pres.had_error) {
        if (pres.error_msg[0]) {
            snprintf(vm->error_msg, sizeof(vm->error_msg), "%s", pres.error_msg);
            vm->had_error = true;
        } else {
            spl_vm_set_error(vm, "Parse error at %d:%d", pres.error_line, pres.error_col);
        }
        if (ast) spl_ast_free(ast);
        vm->current_source = prev_source;
        return 1;
    }

    /* Retain AST on VM so closures/callbacks remain valid */
    if (vm->owned_ast_count >= vm->owned_ast_cap) {
        size_t new_cap = vm->owned_ast_cap ? vm->owned_ast_cap * 2 : 4;
        SplAstNode **new_asts = realloc(vm->owned_asts, new_cap * sizeof(SplAstNode *));
        if (new_asts) {
            vm->owned_asts = new_asts;
            vm->owned_ast_cap = new_cap;
        }
    }
    if (vm->owned_ast_count < vm->owned_ast_cap) {
        vm->owned_asts[vm->owned_ast_count++] = ast;
    }

    SplValue res = spl_run_ast(vm, ast);
    if (out_result) {
        *out_result = res;
    } else {
        spl_val_release(res);
    }

    vm->current_source = prev_source;
    return vm->had_error ? 1 : 0;
}

static bool vm_is_file_loaded(SplVM *vm, const char *path) {
    for (size_t i = 0; i < vm->loaded_file_count; i++) {
        if (strcmp(vm->loaded_files[i], path) == 0) return true;
    }
    return false;
}

static void vm_mark_file_loaded(SplVM *vm, const char *path) {
    if (vm_is_file_loaded(vm, path)) return;
    if (vm->loaded_file_count >= vm->loaded_file_cap) {
        size_t new_cap = vm->loaded_file_cap ? vm->loaded_file_cap * 2 : 8;
        char **arr = realloc(vm->loaded_files, new_cap * sizeof(char *));
        if (!arr) return;
        vm->loaded_files = arr;
        vm->loaded_file_cap = new_cap;
    }
    vm->loaded_files[vm->loaded_file_count++] = strdup(path);
}

static void vm_bind_dotted_module(SplVM *vm, const char *dotted, SplValue mod_map) {
    if (!dotted || !*dotted) return;
    char *copy = strdup(dotted);
    char *dot = strchr(copy, '.');
    if (!dot) {
        spl_vm_set_global(vm, copy, mod_map);
        free(copy);
        return;
    }

    *dot = '\0';
    bool found = false;
    SplValue cur = spl_vm_get_global(vm, copy, &found);
    if (!found || cur.type != VAL_MAP) {
        spl_val_release(cur);
        cur = spl_val_map();
        spl_vm_set_global(vm, copy, cur);
    }

    char *rest = dot + 1;
    while (rest && *rest) {
        char *next_dot = strchr(rest, '.');
        if (!next_dot) {
            spl_map_set(cur, rest, mod_map);
            break;
        }
        *next_dot = '\0';
        bool sub_found = false;
        SplValue sub = spl_map_get(cur, rest, &sub_found);
        if (!sub_found || sub.type != VAL_MAP) {
            spl_val_release(sub);
            sub = spl_val_map();
            spl_map_set(cur, rest, sub);
        }
        spl_val_release(cur);
        cur = sub;
        rest = next_dot + 1;
    }
    spl_val_release(cur);
    free(copy);
}

static char *vm_read_file_str(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); return NULL; }
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

static const char *vm_skip_pkg_header(const char *src) {
    if (!src) return src;
    const char *p = src;
    /* Skip optional shebang line */
    if (p[0] == '#' && p[1] == '!') {
        const char *nl = strchr(p, '\n');
        if (!nl) return p;
        p = nl + 1;
    }
    /* Check Line 1: package=("...") or spl.<filename>.<tag> */
    const char *nl1 = strchr(p, '\n');
    if (nl1 && strncmp(p, "package=(", 9) == 0) {
        p = nl1 + 1;
        return p;
    }
    if (nl1 && strncmp(p, "spl.", 4) == 0 && !memchr(p, '=', (size_t)(nl1 - p)) &&
        !memchr(p, '(', (size_t)(nl1 - p))) {
        p = nl1 + 1;
        /* Check Line 2: <packagename> (dotted identifier, no '=', '(', '{') */
        const char *nl2 = strchr(p, '\n');
        if (nl2) {
            size_t len2 = (size_t)(nl2 - p);
            bool has_dot = memchr(p, '.', len2) != NULL;
            bool is_expr = memchr(p, '=', len2) != NULL ||
                           memchr(p, '(', len2) != NULL ||
                           memchr(p, '{', len2) != NULL;
            if (has_dot && !is_expr) {
                p = nl2 + 1;
            }
        }
    }
    return p;
}

static void vm_load_packages_for_file(SplVM *vm, const char *entry_path) {
    vm_mark_file_loaded(vm, entry_path);

    const char *slash = strrchr(entry_path, '/');
    char *dir = NULL;
    if (slash) {
        size_t len = (size_t)(slash - entry_path);
        dir = malloc(len + 1);
        memcpy(dir, entry_path, len);
        dir[len] = '\0';
    } else {
        dir = strdup(".");
    }

    spl_pkg_scan_dir(&vm->pkg_table, dir);
    free(dir);

    for (size_t i = 0; i < vm->pkg_table.count; i++) {
        const SplPkgEntry *e = &vm->pkg_table.entries[i];
        if (!e->file_path || vm_is_file_loaded(vm, e->file_path)) continue;
        vm_mark_file_loaded(vm, e->file_path);

        char *src = vm_read_file_str(e->file_path);
        if (!src) continue;

        SplParseResult pres;
        SplAstNode *ast = spl_parse(vm_skip_pkg_header(src), &pres);
        free(src);
        if (!ast || pres.had_error) {
            if (ast) spl_ast_free(ast);
            continue;
        }

        if (vm->owned_ast_count >= vm->owned_ast_cap) {
            size_t new_cap = vm->owned_ast_cap ? vm->owned_ast_cap * 2 : 4;
            SplAstNode **new_asts = realloc(vm->owned_asts, new_cap * sizeof(SplAstNode *));
            if (new_asts) {
                vm->owned_asts = new_asts;
                vm->owned_ast_cap = new_cap;
            }
        }
        if (vm->owned_ast_count < vm->owned_ast_cap) {
            vm->owned_asts[vm->owned_ast_count++] = ast;
        }

        SplEnv *mod_env = env_new(vm->globals);
        SplValue res = eval_node(vm, mod_env, ast);
        spl_val_release(res);

        SplValue mod_map = spl_val_map();
        for (size_t s = 0; s < e->symbol_count; s++) {
            SplValue sym_val = spl_val_null();
            if (env_get(mod_env, e->symbols[s], &sym_val)) {
                spl_map_set(mod_map, e->symbols[s], sym_val);
                spl_val_release(sym_val);
            }
        }
        env_release(mod_env);

        if (e->package_name) vm_bind_dotted_module(vm, e->package_name, mod_map);
        if (e->file_id) vm_bind_dotted_module(vm, e->file_id, mod_map);
        spl_val_release(mod_map);
    }
}

int spl_eval_file(SplVM *vm, const char *path, SplValue *out_result) {
    if (!vm || !path) return 1;
    const char *prev_file = vm->current_file;
    vm->current_file = path;
    vm_load_packages_for_file(vm, path);

    char *buf = vm_read_file_str(path);
    if (!buf) {
        spl_vm_set_error(vm, "Could not open/read file '%s'", path);
        return 1;
    }

    SplFileKind kind = SPL_FILE_APP;
    size_t plen = strlen(path);
    if (plen >= 5 && strcmp(path + plen - 5, ".splv") == 0) kind = SPL_FILE_VIEW;
    else if (plen >= 5 && strcmp(path + plen - 5, ".spls") == 0) kind = SPL_FILE_STYLE;
    else if (plen >= 5 && strcmp(path + plen - 5, ".splc") == 0) kind = SPL_FILE_COMPONENT;
    if (kind != SPL_FILE_APP) {
        SplParseResult pres;
        SplAstNode *ast = spl_parse(vm_skip_pkg_header(buf), &pres);
        if (!ast || pres.had_error) {
            spl_vm_set_error(vm, "Parse error at %d:%d: %s",
                             pres.error_line, pres.error_col, pres.error_msg);
            if (ast) spl_ast_free(ast);
            free(buf);
            return 1;
        }
        char err[256];
        if (!spl_validate_file_rules(kind, ast, err, sizeof(err))) {
            spl_vm_set_error(vm, "%s", err);
            spl_ast_free(ast);
            free(buf);
            return 1;
        }
        spl_ast_free(ast);
    }

    int rc = spl_eval_source(vm, vm_skip_pkg_header(buf), out_result);
    vm->current_file = prev_file;
    free(buf);
    return rc;
}
