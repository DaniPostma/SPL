/* interp.c — SPL interpreter: evaluator, stdlib, spl.* import libraries,
 * df.* GUI runtime (headless-stub widgets for the core phase).
 * Pure C11.
 */
#include "spl.h"
#include <time.h>

static bool longjmp_flag = false;      /* return-from-function */
static Value *longjmp_val = NULL;

static Value *call_value(Value *fn, Value **args, int nargs, SplError *err);

Value *widget_method_call(Value *widget, const char *method, Value **args, int nargs, SplError *err);

/* ---------------- function values ---------------- */
static Value *make_func(const char *name, Node *body, Node *params_node, Env *env) {
    Value *v = val_new(V_FUNC);
    v->name = name ? xstrdup(name) : NULL;
    v->body = body;
    v->nparams = params_node ? params_node->nkids : 0;
    v->params = xmalloc(sizeof(char *) * (v->nparams ? v->nparams : 1));
    for (int i = 0; i < v->nparams; i++) v->params[i] = xstrdup(params_node->kids[i]->op);
    v->env = env;
    return v;
}

/* ---------------- eval ---------------- */
static char *dotted_from_member(Node *n, bool *ok) {
    if (n->type == N_IDENT) { *ok = true; return xstrdup(n->op); }
    if (n->type == N_MEMBER) {
        bool k1 = false;
        char *left = dotted_from_member(n->kids[0], &k1);
        if (!k1) { *ok = false; return NULL; }
        char *buf = xmalloc(strlen(left) + strlen(n->op) + 2);
        sprintf(buf, "%s.%s", left, n->op);
        free(left);
        *ok = true;
        return buf;
    }
    *ok = false;
    return NULL;
}

/* baked-in importable libraries (per docs/IMPORTS.md) */
static const char *k_libs[] = { "backgrounds", "animations", "icons", "audio",
                                "net", "storage", "crypto", "charts", "colors", NULL };

static void spl_lib_check(const char *dotted, int line, SplError *err) {
    if (strncmp(dotted, "spl.", 4)) return;
    /* lib name = segment between first and second dot ("colors" in "spl.colors.hex") */
    const char *rest = dotted + 4;
    const char *next = strchr(rest, '.');
    size_t ll = next ? (size_t)(next - rest) : strlen(rest);
    char lib[256];
    snprintf(lib, sizeof(lib), "%.*s", (int)ll, rest);
    /* only enforce the import rule for actual baked-in libraries;
     * spl.Window / spl.Button etc. are widget constructors, always usable */
    bool is_lib = false;
    for (int i = 0; k_libs[i]; i++) if (!strcmp(lib, k_libs[i])) { is_lib = true; break; }
    if (!is_lib) return;
    if (!pkg_is_imported(lib) && !pkg_is_imported(dotted)) {
        snprintf(err->msg, sizeof(err->msg), "line %d: library '%s' not imported — add 'import %s to <package>, <file>' first", line, lib, lib);
        g_err_set = true;
    }
}

Value *eval(Node *n, Env *env, SplError *err) {
    if (g_err_set) return val_null();
    switch (n->type) {
    case N_NUM: return val_num(n->num);
    case N_STR: return val_str(n->op);
    case N_BOOL: return val_bool(n->num != 0);
    case N_NULLLIT: return val_null();

    case N_IDENT: {
        Value *v = env_get(env, n->op);
        if (v) return val_copy(v);
        if (strchr(n->op, '.')) {
            Value *p = pkg_lookup(n->op);
            if (p) { spl_lib_check(n->op, n->line, err); return val_copy(p); }
        }
        snprintf(err->msg, sizeof(err->msg), "line %d: undefined variable '%s'", n->line, n->op);
        g_err_set = true;
        return val_null();
    }

    case N_LIST: {
        Value *l = val_list();
        for (int i = 0; i < n->nkids; i++) list_push(l, val_copy(eval(n->kids[i], env, err)));
        return l;
    }

    case N_MAP: {
        Value *m = val_map();
        for (int i = 0; i + 1 < n->nkids; i += 2) {
            Value *v = eval(n->kids[i + 1], env, err);
            map_set(m, n->kids[i]->op, v);
        }
        return m;
    }

    case N_BINOP: {
        Value *a = eval(n->kids[0], env, err);
        if (g_err_set) return val_null();
        if (!strcmp(n->op, "&&")) { if (!val_truthy(a)) return val_bool(false); Value *b = eval(n->kids[1], env, err); return val_bool(val_truthy(b)); }
        if (!strcmp(n->op, "||")) { if (val_truthy(a)) return val_bool(true); Value *b = eval(n->kids[1], env, err); return val_bool(val_truthy(b)); }
        Value *b = eval(n->kids[1], env, err);
        if (g_err_set) return val_null();
        if (!strcmp(n->op, "==")) return val_bool(val_equal(a, b));
        if (!strcmp(n->op, "!=")) return val_bool(!val_equal(a, b));
        if (!strcmp(n->op, "+")) {
            if (a->t == V_STR || b->t == V_STR) {
                char *sa = val_to_string(a), *sb = val_to_string(b);
                char *buf = xmalloc(strlen(sa) + strlen(sb) + 1);
                sprintf(buf, "%s%s", sa, sb);
                Value *r = val_str(buf);
                free(sa); free(sb); free(buf);
                return r;
            }
            if (a->t == V_LIST && b->t == V_LIST) {
                Value *l = val_list();
                for (int i = 0; i < a->n; i++) list_push(l, val_copy(a->items[i]));
                for (int i = 0; i < b->n; i++) list_push(l, val_copy(b->items[i]));
                return l;
            }
            if (a->t == V_NUM && b->t == V_NUM) return val_num(a->num + b->num);
            snprintf(err->msg, sizeof(err->msg), "line %d: cannot add these values", n->line);
            g_err_set = true; return val_null();
        }
        if (a->t != V_NUM || b->t != V_NUM) {
            snprintf(err->msg, sizeof(err->msg), "line %d: operator '%s' needs numbers", n->line, n->op);
            g_err_set = true; return val_null();
        }
        if (!strcmp(n->op, "-")) return val_num(a->num - b->num);
        if (!strcmp(n->op, "*")) return val_num(a->num * b->num);
        if (!strcmp(n->op, "/")) { if (b->num == 0) { snprintf(err->msg, sizeof(err->msg), "line %d: division by zero", n->line); g_err_set = true; return val_null(); } return val_num(a->num / b->num); }
        if (!strcmp(n->op, "%")) return val_num(fmod(a->num, b->num));
        if (!strcmp(n->op, "<"))  return val_bool(a->num < b->num);
        if (!strcmp(n->op, "<=")) return val_bool(a->num <= b->num);
        if (!strcmp(n->op, ">"))  return val_bool(a->num > b->num);
        if (!strcmp(n->op, ">=")) return val_bool(a->num >= b->num);
        snprintf(err->msg, sizeof(err->msg), "line %d: unknown operator '%s'", n->line, n->op);
        g_err_set = true; return val_null();
    }

    case N_UNOP: {
        Value *a = eval(n->kids[0], env, err);
        if (g_err_set) return val_null();
        if (!strcmp(n->op, "-")) { if (a->t != V_NUM) { snprintf(err->msg, sizeof(err->msg), "line %d: unary '-' needs a number", n->line); g_err_set = true; return val_null(); } return val_num(-a->num); }
        if (!strcmp(n->op, "!")) return val_bool(!val_truthy(a));
        return val_null();
    }

    case N_INDEX: {
        /* O(1) read path: ident-rooted indexing reads the stored value
         * directly and copies only the element */
        Value *c = NULL;
        bool c_owned = false;
        if (n->kids[0]->type == N_IDENT) {
            c = env_get(env, n->kids[0]->op);
            if (!c) { snprintf(err->msg, sizeof(err->msg), "line %d: undefined variable '%s'", n->line, n->kids[0]->op); g_err_set = true; return val_null(); }
        } else {
            c = eval(n->kids[0], env, err);
            c_owned = true;
        }
        if (g_err_set) return val_null();
        Value *i = eval(n->kids[1], env, err);
        if (g_err_set) { if (c_owned) val_free(c); return val_null(); }
        if (c->t == V_LIST || c->t == V_STR) {
            int ix = (int)(i->t == V_NUM ? i->num : -1);
            int len = c->t == V_LIST ? c->n : (int)strlen(c->str);
            if (ix < 0 || ix >= len) { snprintf(err->msg, sizeof(err->msg), "line %d: index %d out of range (len %d)", n->line, ix, len); g_err_set = true; if (c_owned) val_free(c); return val_null(); }
            Value *r;
            if (c->t == V_LIST) r = val_copy(c->items[ix]);
            else { char buf[2] = { c->str[ix], 0 }; r = val_str(buf); }
            if (c_owned) val_free(c);
            return r;
        }
        if (c->t == V_MAP && i->t == V_STR) {
            Value *v = map_get(c, i->str);
            Value *r = v ? val_copy(v) : val_null();
            if (c_owned) val_free(c);
            return r;
        }
        snprintf(err->msg, sizeof(err->msg), "line %d: cannot index this value", n->line);
        g_err_set = true;
        if (c_owned) val_free(c);
        return val_null();
    }

    case N_MEMBER: {
        /* enforce import rule for spl.<lib> member chains */
        if (n->kids[0]->type == N_IDENT && !strcmp(n->kids[0]->op, "spl")) {
            char lib[256];
            snprintf(lib, sizeof(lib), "spl.%s", n->op);
            spl_lib_check(lib, n->line, err);
            if (g_err_set) return val_null();
        }
        Value *obj = NULL;
        bool obj_owned = false;
        if (n->kids[0]->type == N_IDENT) {
            obj = env_get(env, n->kids[0]->op);
            if (!obj) { snprintf(err->msg, sizeof(err->msg), "line %d: undefined variable '%s'", n->line, n->kids[0]->op); g_err_set = true; return val_null(); }
        } else {
            obj = eval(n->kids[0], env, err);
            obj_owned = true;
        }
        if (g_err_set) return val_null();
        if (obj->t == V_MAP) {
            Value *v = map_get(obj, n->op);
            Value *r = v ? val_copy(v) : val_null();
            if (obj_owned) val_free(obj);
            return r;
        }
        if (obj->t == V_WIDGET || obj->t == V_LIST) {
            Value *m = val_cfunc(NULL, n->op);
            /* method binding owns its own copy of the object */
            m->self = obj_owned ? obj : val_copy(obj);    /* transfer ownership of obj to method binding */
            return m;
        }
        if (obj_owned) val_free(obj);
        return val_null();
    }

    case N_CALL: {
        /* str(x) — bare conversion function (str namespace uses member access) */
        if (n->kids[0]->type == N_IDENT && !strcmp(n->kids[0]->op, "str") && n->nkids > 1) {
            Value *v = eval(n->kids[1], env, err);
            if (g_err_set) return val_null();
            char *s2 = val_to_string(v);
            Value *r = val_str(s2);
            free(s2);
            val_free(v);
            return r;
        }
        /* mutating list methods: nums.push(x) / nums.pop() mutate in place */
        if (n->kids[0]->type == N_MEMBER &&
            (n->kids[0]->op && (!strcmp(n->kids[0]->op, "push") || !strcmp(n->kids[0]->op, "pop"))) &&
            n->kids[0]->kids[0]->type == N_IDENT) {
            Value *lv = env_get(env, n->kids[0]->kids[0]->op);
            if (lv && lv->t == V_LIST) {
                Value **margs = xmalloc(sizeof(Value *) * (n->nkids > 1 ? n->nkids - 1 : 1));
                int mn2 = 0;
                for (int i = 1; i < n->nkids; i++) margs[mn2++] = eval(n->kids[i], env, err);
                Value *r;
                if (!strcmp(n->kids[0]->op, "push")) {
                    for (int i = 0; i < mn2; i++) list_push(lv, val_copy(margs[i]));
                    r = val_copy(lv);
                } else {
                    r = lv->n > 0 ? val_copy(lv->items[--lv->n]) : val_null();
                }
                for (int i = 0; i < mn2; i++) val_free(margs[i]);
                free(margs);
                return r;
            }
        }
        /* mutating lib calls with a variable first arg:
         * list.push(nums, x), list.pop(nums), map.del(m, "k") */
        if (n->kids[0]->type == N_MEMBER && n->kids[0]->kids[0]->type == N_IDENT &&
            n->nkids > 1 && n->kids[1]->type == N_IDENT) {
            const char *ns = n->kids[0]->kids[0]->op;
            const char *mnm = n->kids[0]->op;
            bool mut = (!strcmp(ns, "list") && (!strcmp(mnm, "push") || !strcmp(mnm, "pop"))) ||
                       (!strcmp(ns, "map") && !strcmp(mnm, "del"));
            if (mut) {
                Value *lv = env_get(env, n->kids[1]->op);
                if (lv) {
                    Value **margs = xmalloc(sizeof(Value *) * (n->nkids > 1 ? n->nkids - 1 : 1));
                    int mn2 = 0;
                    margs[mn2++] = lv;   /* the real stored value, mutated in place */
                    for (int i = 2; i < n->nkids; i++) margs[mn2++] = eval(n->kids[i], env, err);
                    Value *nsmap = env_get(env, ns);
                    Value *cf = nsmap ? map_get(nsmap, mnm) : NULL;
                    Value *r = NULL;
                    if (cf && cf->t == V_CFUNC && cf->fn) {
                        Value out;
                        memset(&out, 0, sizeof(out));
                        if (cf->fn(margs, mn2, &out, err->msg, sizeof(err->msg)) == 0) r = val_copy(&out);
                        else g_err_set = true;
                        free(out.str);
                        for (int i = 0; i < out.n; i++) val_free(out.items[i]);
                        free(out.items);
                        for (int i = 0; i < out.mn; i++) { free(out.keys[i]); val_free(out.vals[i]); }
                        free(out.keys); free(out.vals);
                    }
                    for (int i = 1; i < mn2; i++) val_free(margs[i]);
                    free(margs);
                    if (r) return r;
                    if (g_err_set) return val_null();
                }
            }
        }
        bool ok = false;
        char *dotted = dotted_from_member(n->kids[0], &ok);
        Value *fn = NULL;
        bool used_pkg = false;
        if (ok && dotted && strchr(dotted, '.')) {
            fn = pkg_lookup(dotted);
            if (fn) {
                spl_lib_check(dotted, n->line, err);
                if (g_err_set) { free(dotted); return val_null(); }
                used_pkg = true;
            }
        }
        Value *callee;
        if (used_pkg) callee = val_copy(fn);
        else callee = eval(n->kids[0], env, err);
        if (g_err_set) { free(dotted); return val_null(); }

        Value **args = xmalloc(sizeof(Value *) * (n->nkids > 1 ? n->nkids - 1 : 1));
        int nargs = 0;
        for (int i = 1; i < n->nkids; i++) args[nargs++] = eval(n->kids[i], env, err);
        Value *r = call_value(callee, args, nargs, err);
        if (g_err_set && !err->line) err->line = n->line;
        for (int i = 0; i < nargs; i++) val_free(args[i]);
        free(args);
        if (used_pkg) val_free(callee);
        free(dotted);
        return r;
    }

    case N_ASSIGN: {
        Value *v = eval(n->kids[1], env, err);
        if (g_err_set) return val_null();
        Node *target = n->kids[0];
        if (target->type == N_IDENT) {
            if (!env_assign(env, target->op, val_copy(v)))
                env_set(env, target->op, val_copy(v));
            return val_copy(v);
        }
        if (target->type == N_INDEX) {
            /* index-assign mutates the real stored value when the container
             * is a plain variable (a[0] = x, m["k"] = v) */
            Value *c = NULL;
            if (target->kids[0]->type == N_IDENT) {
                c = env_get(env, target->kids[0]->op);
                if (!c) { snprintf(err->msg, sizeof(err->msg), "line %d: undefined variable '%s'", n->line, target->kids[0]->op); g_err_set = true; return val_null(); }
            } else {
                c = eval(target->kids[0], env, err);
            }
            Value *i = eval(target->kids[1], env, err);
            if (c->t == V_LIST && i->t == V_NUM) {
                int ix = (int)i->num;
                if (ix >= 0 && ix < c->n) { val_free(c->items[ix]); c->items[ix] = val_copy(v); }
                else if (ix == c->n) list_push(c, val_copy(v));
            } else if (c->t == V_MAP && i->t == V_STR) {
                map_set(c, i->str, val_copy(v));
            }
            return val_copy(v);
        }
        if (target->type == N_MEMBER) {
            Value *c = NULL;
            if (target->kids[0]->type == N_IDENT) {
                c = env_get(env, target->kids[0]->op);
                if (!c) { snprintf(err->msg, sizeof(err->msg), "line %d: undefined variable '%s'", n->line, target->kids[0]->op); g_err_set = true; return val_null(); }
            } else {
                c = eval(target->kids[0], env, err);
            }
            if (c->t == V_MAP) map_set(c, target->op, val_copy(v));
            return val_copy(v);
        }
        snprintf(err->msg, sizeof(err->msg), "line %d: invalid assignment target", n->line);
        g_err_set = true;
        return val_null();
    }

    case N_BLOCK: {
        Value *last = val_null();
        for (int i = 0; i < n->nkids; i++) {
            val_free(last);
            last = eval(n->kids[i], env, err);
            if (g_err_set || longjmp_flag) return last;
        }
        return last;
    }

    case N_IF: {
        Value *c = eval(n->kids[0], env, err);
        if (g_err_set) return val_null();
        if (val_truthy(c)) return eval(n->kids[1], env, err);
        if (n->nkids > 2) return eval(n->kids[2], env, err);
        return val_null();
    }

    case N_WHILE: {
        Value *last = val_null();
        for (;;) {
            Value *c = eval(n->kids[0], env, err);
            if (g_err_set) return val_null();
            if (!val_truthy(c)) break;
            val_free(last);
            last = eval(n->kids[1], env, err);
            if (g_err_set || longjmp_flag) break;
        }
        return last;
    }

    case N_FORIN: {
        Value *coll = eval(n->kids[0], env, err);
        if (g_err_set) return val_null();
        Value *last = val_null();
        Env *scope = env_new(env);
        if (coll->t == V_LIST) {
            for (int i = 0; i < coll->n; i++) {
                env_set(scope, n->op, val_copy(coll->items[i]));
                val_free(last);
                last = eval(n->kids[1], scope, err);
                if (g_err_set || longjmp_flag) break;
            }
        } else if (coll->t == V_MAP) {
            for (int i = 0; i < coll->mn; i++) {
                env_set(scope, n->op, val_str(coll->keys[i]));
                val_free(last);
                last = eval(n->kids[1], scope, err);
                if (g_err_set || longjmp_flag) break;
            }
        } else if (coll->t == V_STR) {
            int len = (int)strlen(coll->str);
            for (int i = 0; i < len; i++) {
                char buf[2] = { coll->str[i], 0 };
                env_set(scope, n->op, val_str(buf));
                val_free(last);
                last = eval(n->kids[1], scope, err);
                if (g_err_set || longjmp_flag) break;
            }
        }
        val_free(coll);
        return last;
    }

    case N_RETURN:
        longjmp_val = n->nkids > 0 ? eval(n->kids[0], env, err) : val_null();
        longjmp_flag = true;
        return longjmp_val;

    case N_FUNCDEF: {
        Value *f = make_func(n->op, n->kids[1], n->kids[0], env);
        env_set(env, n->op, f);
        /* register under package namespace if header declared one — done by main */
        return val_null();
    }

    case N_LAMBDA:
        return make_func(NULL, n->kids[0], NULL, env);

    default: return val_null();
    }
}

/* ---------------- call ---------------- */
static Value *call_value(Value *fn, Value **args, int nargs, SplError *err) {
    if (g_err_set) return val_null();
    if (fn->t == V_CFUNC) {
        if (!fn->fn) {
            if (fn->self) {
                Value *self = fn->self;
                fn->self = NULL;
                Value *r;
                if (self->t == V_LIST) r = list_method_call(self, fn->name, args, nargs, err);
                else r = widget_method_call(self, fn->name, args, nargs, err);
                val_free(self);
                return r;
            }
            snprintf(err->msg, sizeof(err->msg), "line ?: unknown method '%s'", fn->name ? fn->name : "?");
            g_err_set = true;
            return val_null();
        }
        Value out;
        memset(&out, 0, sizeof(out));
        g_err = err;
        int rc = fn->fn(args, nargs, &out, err->msg, sizeof(err->msg));
        if (rc != 0) { g_err_set = true; return val_null(); }
        Value *r = val_copy(&out);
        free(out.str);
        for (int i = 0; i < out.n; i++) val_free(out.items[i]);
        free(out.items);
        for (int i = 0; i < out.mn; i++) { free(out.keys[i]); val_free(out.vals[i]); }
        free(out.keys); free(out.vals);
        free(out.name); free(out.wtype);
        return r;
    }
    if (fn->t == V_FUNC) {
        if (nargs != fn->nparams) {
            snprintf(err->msg, sizeof(err->msg), "function '%s' expects %d args, got %d",
                     fn->name ? fn->name : "lambda", fn->nparams, nargs);
            g_err_set = true;
            return val_null();
        }
        Env *scope = env_new(fn->env);
        for (int i = 0; i < nargs; i++) env_set(scope, fn->params[i], val_copy(args[i]));
        bool saved_flag = longjmp_flag;
        Value *saved_val = longjmp_val;
        longjmp_flag = false;
        longjmp_val = NULL;
        Value *r = eval(fn->body, scope, err);
        Value *ret;
        if (longjmp_flag) {
            ret = longjmp_val ? longjmp_val : val_null();
        } else {
            ret = r;
        }
        longjmp_flag = saved_flag;
        longjmp_val = saved_val;
        return ret;
    }
    if (fn->t == V_WIDGET) {
        return widget_method_call(fn, NULL, args, nargs, err);
    }
    snprintf(err->msg, sizeof(err->msg), "value is not callable");
    g_err_set = true;
    return val_null();
}

/* ================= stdlib ================= */
static Value out_num(double d) { Value v; memset(&v, 0, sizeof(v)); v.t = V_NUM; v.num = d; return v; }
static Value out_str(const char *s) { Value v; memset(&v, 0, sizeof(v)); v.t = V_STR; v.str = xstrdup(s); return v; }
static Value out_bool(bool b) { Value v; memset(&v, 0, sizeof(v)); v.t = V_BOOL; v.b = b; return v; }
static Value out_null(void) { Value v; memset(&v, 0, sizeof(v)); v.t = V_NULL; return v; }

#define CFUNC_CAST(fn) ((CFunc)(fn))

static int fn_print(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    (void)eb; (void)ebsz;
    for (int i = 0; i < nargs; i++) {
        char *s = val_to_string(args[i]);
        fputs(s, stdout);
        if (i < nargs - 1) putchar(' ');
        free(s);
    }
    fflush(stdout);
    *out = out_null();
    return 0;
}

static int fn_println(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    fn_print(args, nargs, out, eb, ebsz);
    putchar('\n');
    return 0;
}

static int fn_len(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    if (nargs != 1) { snprintf(eb, ebsz, "len() takes 1 argument"); return 1; }
    if (args[0]->t == V_STR) *out = out_num((double)strlen(args[0]->str));
    else if (args[0]->t == V_LIST) *out = out_num((double)args[0]->n);
    else if (args[0]->t == V_MAP) *out = out_num((double)args[0]->mn);
    else { snprintf(eb, ebsz, "len(): unsupported type"); return 1; }
    return 0;
}

static int fn_str_upper(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    (void)nargs;
    char *s = xstrdup(args[0]->str);
    for (char *c = s; *c; c++) *c = (char)toupper((unsigned char)*c);
    *out = out_str(s);
    free(s);
    return 0;
}
static int fn_str_lower(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    (void)nargs;
    char *s = xstrdup(args[0]->str);
    for (char *c = s; *c; c++) *c = (char)tolower((unsigned char)*c);
    *out = out_str(s);
    free(s);
    return 0;
}
static int fn_str_trim(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    (void)nargs;
    const char *s = args[0]->str;
    while (*s && isspace((unsigned char)*s)) s++;
    size_t l = strlen(s);
    while (l && isspace((unsigned char)s[l - 1])) l--;
    char *buf = xmalloc(l + 1);
    memcpy(buf, s, l); buf[l] = 0;
    *out = out_str(buf);
    free(buf);
    return 0;
}
static int fn_str_split(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    (void)ebsz; (void)eb;
    Value *l = val_list();
    const char *s = args[0]->str, *d = args[1]->str;
    size_t dl = strlen(d);
    const char *p = s;
    for (;;) {
        const char *hit = strstr(p, d);
        if (!hit) { list_push(l, val_str(p)); break; }
        char *part = xmalloc((size_t)(hit - p) + 1);
        memcpy(part, p, (size_t)(hit - p)); part[hit - p] = 0;
        list_push(l, val_str(part));
        free(part);
        p = hit + dl;
    }
    Value *r = val_copy(l);
    val_free(l);
    *out = *r; free(r);
    return 0;
}
static int fn_str_join(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    (void)eb; (void)ebsz;
    size_t cap = 64, len = 0; char *buf = xmalloc(cap);
    for (int i = 0; i < args[0]->n; i++) {
        char *s = val_to_string(args[0]->items[i]);
        size_t need = len + strlen(s) + strlen(args[1]->str) + 2;
        if (need >= cap) { cap = need * 2; buf = xrealloc(buf, cap); }
        if (i) len += (size_t)snprintf(buf + len, cap - len, "%s", args[1]->str);
        len += (size_t)snprintf(buf + len, cap - len, "%s", s);
        free(s);
    }
    *out = out_str(buf);
    free(buf);
    return 0;
}
static int fn_str_contains(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    (void)nargs; (void)eb; (void)ebsz;
    *out = out_bool(strstr(args[0]->str, args[1]->str) != NULL);
    return 0;
}
static int fn_str_starts(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    (void)nargs; (void)eb; (void)ebsz;
    *out = out_bool(strncmp(args[0]->str, args[1]->str, strlen(args[1]->str)) == 0);
    return 0;
}
static int fn_str_ends(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    (void)nargs; (void)eb; (void)ebsz;
    size_t a = strlen(args[0]->str), b = strlen(args[1]->str);
    *out = out_bool(a >= b && !strcmp(args[0]->str + a - b, args[1]->str));
    return 0;
}
static int fn_str_replace(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    (void)nargs; (void)eb; (void)ebsz;
    const char *s = args[0]->str, *f = args[1]->str, *r = args[2]->str;
    size_t fl = strlen(f), rl = strlen(r);
    size_t cap = strlen(s) * (rl ? rl : 1) + 64, len = 0;
    char *buf = xmalloc(cap);
    const char *p = s;
    for (;;) {
        const char *hit = fl ? strstr(p, f) : NULL;
        if (!hit) { size_t sl = strlen(p); if (len + sl + 1 >= cap) { cap += sl + 1; buf = xrealloc(buf, cap); } memcpy(buf + len, p, sl + 1); len += sl; break; }
        size_t pre = (size_t)(hit - p);
        if (len + pre + rl + 1 >= cap) { cap = (len + pre + rl + 1) * 2; buf = xrealloc(buf, cap); }
        memcpy(buf + len, p, pre); len += pre;
        memcpy(buf + len, r, rl); len += rl;
        p = hit + fl;
    }
    buf[len] = 0;
    *out = out_str(buf);
    free(buf);
    return 0;
}
static int fn_str_substr(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    (void)eb; (void)ebsz;
    int len = (int)strlen(args[0]->str);
    int start = (int)args[1]->num;
    int count = nargs > 2 ? (int)args[2]->num : len - start;
    if (start < 0 || start > len || count < 0) count = 0;
    if (start + count > len) count = len - start;
    char *buf = xmalloc((size_t)count + 1);
    memcpy(buf, args[0]->str + start, (size_t)count); buf[count] = 0;
    *out = out_str(buf);
    free(buf);
    return 0;
}

/* math */
static int fn_m_sin(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num(sin(a[0]->num)); return 0; }
static int fn_m_cos(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num(cos(a[0]->num)); return 0; }
static int fn_m_tan(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num(tan(a[0]->num)); return 0; }
static int fn_m_sqrt(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; if (a[0]->num < 0) { snprintf(e, s, "sqrt of negative"); return 1; } *out = out_num(sqrt(a[0]->num)); return 0; }
static int fn_m_pow(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; *out = out_num(pow(a[0]->num, a[1]->num)); return 0; }
static int fn_m_abs(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num(fabs(a[0]->num)); return 0; }
static int fn_m_floor(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num(floor(a[0]->num)); return 0; }
static int fn_m_ceil(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num(ceil(a[0]->num)); return 0; }
static int fn_m_round(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num(round(a[0]->num)); return 0; }
static int fn_m_min(Value **a, int n, Value *out, char *e, size_t s) { (void)e;(void)s; double m = a[0]->num; for (int i = 1; i < n; i++) if (a[i]->num < m) m = a[i]->num; *out = out_num(m); return 0; }
static int fn_m_max(Value **a, int n, Value *out, char *e, size_t s) { (void)e;(void)s; double m = a[0]->num; for (int i = 1; i < n; i++) if (a[i]->num > m) m = a[i]->num; *out = out_num(m); return 0; }
static int fn_m_clamp(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; double x = a[0]->num; if (x < a[1]->num) x = a[1]->num; if (x > a[2]->num) x = a[2]->num; *out = out_num(x); return 0; }
static int fn_m_rand(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num((double)rand() / (double)RAND_MAX); return 0; }
static int fn_m_randint(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; int lo = (int)a[0]->num, hi = (int)a[1]->num; if (hi <= lo) hi = lo + 1; *out = out_num((double)(lo + rand() % (hi - lo))); return 0; }

/* string extras */
static int fn_str_index_of(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;(void)e;(void)s;
    const char *hit = strstr(a[0]->str, a[1]->str);
    *out = out_num(hit ? (double)(hit - a[0]->str) : -1.0);
    return 0;
}
static int fn_str_repeat(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;(void)e;(void)s;
    int cnt = (int)a[1]->num; if (cnt < 0) cnt = 0; if (cnt > 4096) cnt = 4096;
    size_t l = strlen(a[0]->str);
    char *buf = xmalloc(l * (size_t)cnt + 1);
    buf[0] = 0;
    for (int i = 0; i < cnt; i++) strcat(buf, a[0]->str);
    *out = out_str(buf);
    free(buf);
    return 0;
}
static int fn_str_count(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;(void)e;(void)s;
    int c = 0;
    const char *p = a[0]->str;
    size_t dl = strlen(a[1]->str);
    if (!dl) { *out = out_num(0); return 0; }
    while ((p = strstr(p, a[1]->str)) != NULL) { c++; p += dl; }
    *out = out_num((double)c);
    return 0;
}
static int fn_num(Value **args, int nargs, Value *out, char *eb, size_t ebsz) {
    if (nargs != 1) { snprintf(eb, ebsz, "num() takes 1 argument"); return 1; }
    if (args[0]->t == V_NUM) { *out = out_num(args[0]->num); return 0; }
    if (args[0]->t == V_BOOL) { *out = out_num(args[0]->b ? 1.0 : 0.0); return 0; }
    if (args[0]->t == V_STR) {
        char *end; double d = strtod(args[0]->str, &end);
        if (end == args[0]->str) { snprintf(eb, ebsz, "num(): cannot parse '%s'", args[0]->str); return 1; }
        *out = out_num(d); return 0;
    }
    snprintf(eb, ebsz, "num(): unsupported type"); return 1;
}
static int fn_m_sign(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num(a[0]->num > 0 ? 1.0 : a[0]->num < 0 ? -1.0 : 0.0); return 0; }
static int fn_m_log(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; if (a[0]->num <= 0) { snprintf(e, s, "log of non-positive"); return 1; } *out = out_num(log(a[0]->num)); return 0; }
static int fn_m_exp(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num(exp(a[0]->num)); return 0; }
static int fn_m_hypot(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; *out = out_num(hypot(a[0]->num, a[1]->num)); return 0; }

/* time */
static int fn_t_now(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num((double)time(NULL)); return 0; }
static int fn_t_nowms(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num((double)(time(NULL) * 1000)); return 0; }
static int fn_t_sleep(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; struct timespec ts = { (time_t)a[0]->num, (long)((a[0]->num - (long)a[0]->num) * 1e9) }; nanosleep(&ts, NULL); *out = out_null(); return 0; }
static int fn_t_format(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n; (void)e; (void)s;
    time_t t = (time_t)a[0]->num;
    struct tm *tm = localtime(&t);
    char buf[128];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", tm);
    *out = out_str(buf);
    return 0;
}

/* fs */
static int fn_f_exists(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; FILE *f = fopen(a[0]->str, "r"); if (f) fclose(f); *out = out_bool(f != NULL); return 0; }
static int fn_f_read(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;
    FILE *f = fopen(a[0]->str, "rb");
    if (!f) { snprintf(e, s, "fs.read: cannot open '%s'", a[0]->str); return 1; }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = xmalloc((size_t)sz + 1);
    size_t rd = fread(buf, 1, (size_t)sz, f);
    buf[rd] = 0;
    fclose(f);
    *out = out_str(buf);
    free(buf);
    return 0;
}
static int fn_f_write(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;
    FILE *f = fopen(a[0]->str, "wb");
    if (!f) { snprintf(e, s, "fs.write: cannot open '%s'", a[0]->str); return 1; }
    char *data = val_to_string(a[1]);
    fwrite(data, 1, strlen(data), f);
    free(data);
    fclose(f);
    *out = out_null();
    return 0;
}
static int fn_f_append(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;
    FILE *f = fopen(a[0]->str, "ab");
    if (!f) { snprintf(e, s, "fs.append: cannot open '%s'", a[0]->str); return 1; }
    char *data = val_to_string(a[1]);
    fwrite(data, 1, strlen(data), f);
    free(data);
    fclose(f);
    *out = out_null();
    return 0;
}
static int fn_f_remove(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; *out = out_bool(remove(a[0]->str) == 0); return 0; }

/* list */
static int fn_l_len(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; *out = out_num((double)a[0]->n); return 0; }
static int fn_l_push(Value **a, int n, Value *out, char *e, size_t s) { (void)e;(void)s; for (int i = 1; i < n; i++) list_push(a[0], val_copy(a[i])); *out = out_null(); return 0; }
static int fn_l_pop(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; if (a[0]->n == 0) { *out = out_null(); return 0; } Value *r = val_copy(a[0]->items[--a[0]->n]); *out = *r; free(r); return 0; }
static int fn_l_reverse(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;(void)e;(void)s;
    Value *l = val_list();
    for (int i = a[0]->n - 1; i >= 0; i--) list_push(l, val_copy(a[0]->items[i]));
    Value *r = val_copy(l); val_free(l);
    *out = *r; free(r);
    return 0;
}
static int fn_l_contains(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;(void)e;(void)s;
    bool found = false;
    for (int i = 0; i < a[0]->n && !found; i++) found = val_equal(a[0]->items[i], a[1]);
    *out = out_bool(found);
    return 0;
}
static int fn_l_index_of(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;(void)e;(void)s;
    for (int i = 0; i < a[0]->n; i++) if (val_equal(a[0]->items[i], a[1])) { *out = out_num((double)i); return 0; }
    *out = out_num(-1.0);
    return 0;
}
static int cmp_items(const void *x, const void *y) {
    const Value *a = *(const Value * const *)x, *b = *(const Value * const *)y;
    if (a->t == V_NUM && b->t == V_NUM) return (a->num > b->num) - (a->num < b->num);
    char *sa = val_to_string((Value *)a), *sb = val_to_string((Value *)b);
    int r = strcmp(sa, sb);
    free(sa); free(sb);
    return r;
}
static void fill_sorted(Value *src, Value *out_list) {
    Value **tmp = xmalloc((size_t)(src->n ? src->n : 1) * sizeof(Value *));
    memcpy(tmp, src->items, (size_t)src->n * sizeof(Value *));
    qsort(tmp, (size_t)src->n, sizeof(Value *), cmp_items);
    for (int i = 0; i < src->n; i++) list_push(out_list, val_copy(tmp[i]));
    free(tmp);
}
static int fn_l_sort(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;(void)e;(void)s;
    Value *l = val_list();
    fill_sorted(a[0], l);
    Value *r = val_copy(l); val_free(l);
    *out = *r; free(r);
    return 0;
}
static int fn_l_slice(Value **a, int n, Value *out, char *e, size_t s) {
    (void)e;(void)s;
    int len = a[0]->n, start = (int)a[1]->num, count = n > 2 ? (int)a[2]->num : len - start;
    if (start < 0 || start > len || count < 0) count = 0;
    if (start + count > len) count = len - start;
    Value *l = val_list();
    for (int i = 0; i < count; i++) list_push(l, val_copy(a[0]->items[start + i]));
    Value *r = val_copy(l); val_free(l);
    *out = *r; free(r);
    return 0;
}
static int fn_l_first(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; *out = a[0]->n ? *val_copy(a[0]->items[0]) : out_null(); return 0; }
static int fn_l_last(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; *out = a[0]->n ? *val_copy(a[0]->items[a[0]->n - 1]) : out_null(); return 0; }

/* map */
static int fn_m_keys(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;(void)e;(void)s;
    Value *l = val_list();
    for (int i = 0; i < a[0]->mn; i++) list_push(l, val_str(a[0]->keys[i]));
    Value *r = val_copy(l); val_free(l);
    *out = *r; free(r);
    return 0;
}
static int fn_m_values(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;(void)e;(void)s;
    Value *l = val_list();
    for (int i = 0; i < a[0]->mn; i++) list_push(l, val_copy(a[0]->vals[i]));
    Value *r = val_copy(l); val_free(l);
    *out = *r; free(r);
    return 0;
}
static int fn_m_has(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s; *out = out_bool(map_get(a[0], a[1]->str) != NULL); return 0; }
static int fn_m_del(Value **a, int n, Value *out, char *e, size_t s) {
    (void)e;(void)s;
    Value *m = a[0]; const char *k = a[1]->str;
    for (int i = 0; i < m->mn; i++) {
        if (!strcmp(m->keys[i], k)) {
            free(m->keys[i]);
            val_free(m->vals[i]);
            memmove(m->keys + i, m->keys + i + 1, (size_t)(m->mn - i - 1) * sizeof(char *));
            memmove(m->vals + i, m->vals + i + 1, (size_t)(m->mn - i - 1) * sizeof(Value *));
            m->mn--;
            *out = out_bool(true);
            return 0;
        }
    }
    *out = out_bool(false);
    return 0;
}

/* sys */
Value *g_sys_args = NULL;
static int fn_s_exit(Value **a, int n, Value *out, char *e, size_t s) { (void)n;(void)e;(void)s;(void)out; exit(a && n ? (int)a[0]->num : 0); }
static int fn_s_args(Value **a, int n, Value *out, char *e, size_t s) { (void)a;(void)n;(void)e;(void)s; if (g_sys_args) { *out = *val_copy(g_sys_args); } else *out = out_null(); return 0; }
static int fn_s_env(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n;(void)e;(void)s;
    const char *v = getenv(a[0]->str);
    *out = v ? out_str(v) : out_null();
    return 0;
}

static char *args_str_or_null(Value *v) { return v->t == V_STR ? xstrdup(v->str) : NULL; }

/* spl.colors lib functions */
static int fn_c_hex(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n; (void)e; (void)s;
    char buf[16];
    snprintf(buf, sizeof(buf), "#%02X%02X%02X", (int)a[0]->num, (int)a[1]->num, (int)a[2]->num);
    *out = out_str(buf);
    return 0;
}
static int fn_c_lighten(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n; (void)e; (void)s;
    char *base = args_str_or_null(a[0]);
    if (!base) { snprintf(e, s, "colors.lighten: expected color string"); return 1; }
    char buf[256];
    snprintf(buf, sizeof(buf), "lighten(%s, %g)", base, a[1]->num);
    free(base);
    *out = out_str(buf);
    return 0;
}
static int fn_c_darken(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n; (void)e; (void)s;
    char *base = args_str_or_null(a[0]);
    if (!base) { snprintf(e, s, "colors.darken: expected color string"); return 1; }
    char buf[256];
    snprintf(buf, sizeof(buf), "darken(%s, %g)", base, a[1]->num);
    free(base);
    *out = out_str(buf);
    return 0;
}

/* ================= df.* GUI runtime (headless stub) =================
 * In the core phase the GUI runtime registers real widgets when a display
 * is available; headless it runs an event-less mock so scripts are testable.
 */
static int widgets_alive = 0;
static Value *g_widget_reg[256];
static int g_nwidget_reg = 0;

/* widgets are mutated through method calls, so method dispatch must operate
 * on the canonical registered object, not on copies */
static Value *widget_canonical(Value *w) {
    Value *meta = map_get(w, "_meta");
    Value *idv = meta ? map_get(meta, "id") : NULL;
    if (idv && idv->t == V_NUM) {
        int id = (int)idv->num;
        if (id >= 0 && id < g_nwidget_reg) return g_widget_reg[id];
    }
    return w;
}

static int fn_df_window(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n; (void)e; (void)s;
    char *title = n >= 1 ? val_to_string(a[0]) : xstrdup("SPL");
    double w = n >= 2 ? a[1]->num : 400, h = n >= 3 ? a[2]->num : 300;
    widgets_alive++;
    Value *win = val_new(V_WIDGET);
    win->wtype = xstrdup("Window");
    Value *meta = val_map();
    map_set(meta, "title", val_str(title));
    map_set(meta, "w", val_num(w));
    map_set(meta, "h", val_num(h));
    win->str = NULL;
    map_set((Value *)win, "_meta", meta);   /* V_WIDGET holds children in keys/vals arrays */
    free(title);
    Value *r = val_copy(win);
    val_free(win);
    { Value *rm2 = map_get(r, "_meta"); if (rm2) map_set(rm2, "id", val_num((double)g_nwidget_reg)); }
    if (g_nwidget_reg < 256) g_widget_reg[g_nwidget_reg++] = val_copy(r);  /* registry owns canonical copy */
    *out = *r; free(r);
    return 0;
}

Value *list_method_call(Value *list, const char *method, Value **args, int nargs, SplError *err) {
    (void)nargs;
    if (!strcmp(method, "push")) {
        for (int i = 0; i < nargs; i++) list_push(list, val_copy(args[i]));
        return val_copy(list);
    }
    if (!strcmp(method, "pop")) {
        if (list->n == 0) return val_null();
        Value *r = val_copy(list->items[--list->n]);
        return r;
    }
    if (!strcmp(method, "reverse")) {
        Value *l = val_list();
        for (int i = list->n - 1; i >= 0; i--) list_push(l, val_copy(list->items[i]));
        return l;
    }
    if (!strcmp(method, "sort")) {
        Value *l = val_list();
        fill_sorted(list, l);
        return l;
    }
    if (!strcmp(method, "index_of")) {
        for (int i = 0; i < list->n; i++) if (val_equal(list->items[i], args[0])) return val_num((double)i);
        return val_num(-1.0);
    }
    if (!strcmp(method, "contains")) {
        for (int i = 0; i < list->n; i++) if (val_equal(list->items[i], args[0])) return val_bool(true);
        return val_bool(false);
    }
    if (!strcmp(method, "first")) return list->n ? val_copy(list->items[0]) : val_null();
    if (!strcmp(method, "last")) return list->n ? val_copy(list->items[list->n - 1]) : val_null();
    if (!strcmp(method, "slice")) {
        int len = list->n, start = nargs ? (int)args[0]->num : 0, count = nargs > 1 ? (int)args[1]->num : len - start;
        if (start < 0 || start > len || count < 0) count = 0;
        if (start + count > len) count = len - start;
        Value *l = val_list();
        for (int i = 0; i < count; i++) list_push(l, val_copy(list->items[start + i]));
        return l;
    }
    if (!strcmp(method, "join")) {
        const char *sep = nargs && args[0]->t == V_STR ? args[0]->str : "";
        size_t cap = 64, len = 0; char *buf = xmalloc(cap);
        for (int i = 0; i < list->n; i++) {
            char *s = val_to_string(list->items[i]);
            size_t need = len + strlen(s) + strlen(sep) + 2;
            if (need >= cap) { cap = need * 2; buf = xrealloc(buf, cap); }
            if (i) len += (size_t)snprintf(buf + len, cap - len, "%s", sep);
            len += (size_t)snprintf(buf + len, cap - len, "%s", s);
            free(s);
        }
        Value *r = val_str(buf);
        free(buf);
        return r;
    }
    snprintf(err->msg, sizeof(err->msg), "unknown list method '%s'", method);
    g_err_set = true;
    return val_null();
}

Value *widget_method_call(Value *widget, const char *method, Value **args, int nargs, SplError *err) {
    (void)nargs;
    widget = widget_canonical(widget);
    const char *t = widget->wtype ? widget->wtype : "Widget";
    if (!method) {
        /* widget used directly as callable: treat as generic constructor call */
        method = "call";
    }
    if (!strcmp(t, "Window")) {
        if (!strcmp(method, "theme")) { fprintf(stderr, "[gui] window.theme(\"%s\")\n", nargs ? (args[0]->t == V_STR ? args[0]->str : "?") : "?"); return val_copy(widget); }
        if (!strcmp(method, "add")) {
            Value *meta = map_get(widget, "_meta");
            Value *kids = meta ? map_get(meta, "children") : NULL;
            if (!kids || kids->t != V_LIST) { kids = val_list(); if (meta) map_set(meta, "children", kids); }
            if (nargs >= 1) list_push(kids, val_copy(args[0]));
            return val_copy(widget);
        }
        if (!strcmp(method, "show")) {
            fprintf(stderr, "[gui] window.show() — headless stub: firing button callbacks once\n");
            Value *meta = map_get(widget, "_meta");
            Value *kids = meta ? map_get(meta, "children") : NULL;
            if (kids) {
                for (int i = 0; i < kids->n; i++) {
                    Value *k = kids->items[i];
                    if (k->t != V_WIDGET || !k->wtype || strcmp(k->wtype, "Button")) continue;
                    Value *km = map_get(k, "_meta");
                    Value *cb = km ? map_get(km, "callback") : NULL;
                    if (cb && cb->t == V_FUNC) {
                        Value *r = call_value(cb, NULL, 0, err);
                        if (g_err_set) fprintf(stderr, "[gui] callback error: %s\n", err->msg);
                        val_free(r);
                    }
                }
            }
            return val_null();
        }
    }
    if (!strcmp(t, "Label") && !strcmp(method, "set_text")) {
        if (nargs && args[0]->t == V_STR) {
            Value *meta = map_get(widget, "_meta");
            if (meta) map_set(meta, "text", val_copy(args[0]));
            char *txt = val_to_string(args[0]);
            fprintf(stderr, "[gui] Label.set_text(\"%s\")\n", txt);
            free(txt);
        }
        return val_null();
    }
    if (!strcmp(method, "pos")) {
        fprintf(stderr, "[gui] %s.pos(%g, %g)\n", t,
                nargs ? args[0]->num : 0, nargs > 1 ? args[1]->num : 0);
        return val_copy(widget);
    }
    if (!strcmp(method, "get_text") || !strcmp(method, "get_value")) return val_null();
    if (!strcmp(method, "call")) {
        /* generic df.* widget constructor already returned; ignore */
        return val_copy(widget);
    }
    (void)err;
    return val_copy(widget);
}

/* generic df.* constructors */
static int fn_df_generic(Value **a, int n, Value *out, char *e, size_t s) {
    /* name passed via closure is unavailable here; use a table of constructors instead */
    (void)a; (void)n; (void)e; (void)s;
    Value *w = val_new(V_WIDGET);
    w->wtype = xstrdup("Widget");
    Value *r = val_copy(w);
    val_free(w);
    *out = *r; free(r);
    return 0;
}

#define DF_CTOR(name, wt) \
static int fn_df_##name(Value **a, int n, Value *out, char *e, size_t s) { \
    (void)n; (void)e; (void)s; \
    Value *w = val_new(V_WIDGET); \
    w->wtype = xstrdup(wt); \
    Value *meta = val_map(); \
    if (n >= 1 && a[0]->t == V_STR) map_set(meta, "text", val_copy(a[0])); \
    if (n >= 2 && a[1]->t == V_FUNC) map_set(meta, "callback", val_copy(a[1])); \
    else if (n >= 2 && a[1]->t == V_NUM) map_set(meta, "arg1", val_num(a[1]->num)); \
    map_set(w, "_meta", meta); \
    Value *r = val_copy(w); val_free(w); \
    { Value *rm2 = map_get(r, "_meta"); if (rm2) map_set(rm2, "id", val_num((double)g_nwidget_reg)); } \
    if (g_nwidget_reg < 256) g_widget_reg[g_nwidget_reg++] = val_copy(r); \
    *out = *r; free(r); \
    return 0; }

DF_CTOR(button, "Button")
DF_CTOR(label, "Label")
DF_CTOR(input, "Input")
DF_CTOR(box, "Box")
DF_CTOR(row, "Row")
DF_CTOR(col, "Col")
DF_CTOR(slider, "Slider")
DF_CTOR(check, "Check")
DF_CTOR(canvas, "Canvas")
DF_CTOR(textarea, "Textarea")
DF_CTOR(dropdown, "Dropdown")
DF_CTOR(progress, "Progress")
DF_CTOR(tabs, "Tabs")
DF_CTOR(modal, "Modal")

static int fn_df_alert(Value **a, int n, Value *out, char *e, size_t s) {
    (void)n; (void)e; (void)s;
    char *msg = n ? val_to_string(a[0]) : xstrdup("");
    fprintf(stderr, "[gui] Alert: %s\n", msg);
    free(msg);
    *out = out_null();
    return 0;
}

/* ================= registration ================= */
static void reg(Env *g, const char *ns, const char *name, CFunc fn) {
    if (ns) {
        Value *m = env_get(g, ns);
        if (!m || m->t != V_MAP) { m = val_map(); env_set(g, ns, m); }
        map_set(m, name, val_cfunc(fn, name));
    } else {
        env_set(g, name, val_cfunc(fn, name));
    }
}

void stdlib_install(Env *g, SplError *err) {
    (void)err;
    srand((unsigned)time(NULL));

    reg(g, NULL, "print", fn_print);
    reg(g, NULL, "println", fn_println);
    reg(g, NULL, "len", fn_len);

    reg(g, "str", "len", fn_len);
    reg(g, "str", "upper", fn_str_upper);
    reg(g, "str", "lower", fn_str_lower);
    reg(g, "str", "trim", fn_str_trim);
    reg(g, "str", "split", fn_str_split);
    reg(g, "str", "join", fn_str_join);
    reg(g, "str", "contains", fn_str_contains);
    reg(g, "str", "starts_with", fn_str_starts);
    reg(g, "str", "ends_with", fn_str_ends);
    reg(g, "str", "replace", fn_str_replace);
    reg(g, "str", "substr", fn_str_substr);
    reg(g, "str", "index_of", fn_str_index_of);
    reg(g, "str", "repeat", fn_str_repeat);
    reg(g, "str", "count", fn_str_count);
    reg(g, NULL, "num", fn_num);

    reg(g, "math", "sin", fn_m_sin);
    reg(g, "math", "cos", fn_m_cos);
    reg(g, "math", "tan", fn_m_tan);
    reg(g, "math", "sqrt", fn_m_sqrt);
    reg(g, "math", "pow", fn_m_pow);
    reg(g, "math", "abs", fn_m_abs);
    reg(g, "math", "floor", fn_m_floor);
    reg(g, "math", "ceil", fn_m_ceil);
    reg(g, "math", "round", fn_m_round);
    reg(g, "math", "min", fn_m_min);
    reg(g, "math", "max", fn_m_max);
    reg(g, "math", "clamp", fn_m_clamp);
    reg(g, "math", "rand", fn_m_rand);
    reg(g, "math", "randint", fn_m_randint);
    reg(g, "math", "sign", fn_m_sign);
    reg(g, "math", "log", fn_m_log);
    reg(g, "math", "exp", fn_m_exp);
    reg(g, "math", "hypot", fn_m_hypot);
    { Value *m = env_get(g, "math"); map_set(m, "PI", val_num(3.14159265358979)); map_set(m, "E", val_num(2.71828182845905)); }

    reg(g, "time", "now", fn_t_now);
    reg(g, "time", "now_ms", fn_t_nowms);
    reg(g, "time", "sleep", fn_t_sleep);
    reg(g, "time", "format", fn_t_format);

    reg(g, "fs", "exists", fn_f_exists);
    reg(g, "fs", "read", fn_f_read);
    reg(g, "fs", "write", fn_f_write);
    reg(g, "fs", "append", fn_f_append);
    reg(g, "fs", "remove", fn_f_remove);

    reg(g, "list", "len", fn_l_len);
    reg(g, "list", "push", fn_l_push);
    reg(g, "list", "pop", fn_l_pop);
    reg(g, "list", "reverse", fn_l_reverse);
    reg(g, "list", "contains", fn_l_contains);
    reg(g, "list", "index_of", fn_l_index_of);
    reg(g, "list", "sort", fn_l_sort);
    reg(g, "list", "slice", fn_l_slice);
    reg(g, "list", "first", fn_l_first);
    reg(g, "list", "last", fn_l_last);

    reg(g, "map", "keys", fn_m_keys);
    reg(g, "map", "values", fn_m_values);
    reg(g, "map", "has", fn_m_has);
    reg(g, "map", "del", fn_m_del);

    reg(g, "sys", "exit", fn_s_exit);
    reg(g, "sys", "args", fn_s_args);
    reg(g, "sys", "env", fn_s_env);

    /* df.* GUI namespace */
    reg(g, "df", "Window", fn_df_window);
    reg(g, "df", "Button", fn_df_button);
    reg(g, "df", "Label", fn_df_label);
    reg(g, "df", "Input", fn_df_input);
    reg(g, "df", "Box", fn_df_box);
    reg(g, "df", "Row", fn_df_row);
    reg(g, "df", "Col", fn_df_col);
    reg(g, "df", "Slider", fn_df_slider);
    reg(g, "df", "Check", fn_df_check);
    reg(g, "df", "Canvas", fn_df_canvas);
    reg(g, "df", "Textarea", fn_df_textarea);
    reg(g, "df", "Dropdown", fn_df_dropdown);
    reg(g, "df", "Progress", fn_df_progress);
    reg(g, "df", "Tabs", fn_df_tabs);
    reg(g, "df", "Modal", fn_df_modal);
    reg(g, "df", "Alert", fn_df_alert);

    /* spl.* baked-in libraries (usable only after import) */
    {
        Value *splns = val_map();
        Value *c = val_map();
        map_set(c, "hex", val_cfunc(fn_c_hex, "hex"));
        map_set(c, "lighten", val_cfunc(fn_c_lighten, "lighten"));
        map_set(c, "darken", val_cfunc(fn_c_darken, "darken"));
        map_set(splns, "colors", c);
        /* widget constructors mirrored under spl.* for 3-line-header aliases */
        Value *dfns = env_get(g, "df");
        if (dfns) for (int i = 0; i < dfns->mn; i++) map_set(splns, dfns->keys[i], val_copy(dfns->vals[i]));
        env_set(g, "spl", splns);
    }

    /* package roots */
    pkg_register_ns("spl");
    pkg_register_ns("df");
}

/* ================= symbol metadata (language server) ================= */
static const SplSymbolInfo g_symbols[] = {
    /* keywords & top-level */
    {"df",        "keyword", "df name(params) { ... } — define a function"},
    {"if",        "keyword", "if (cond) { ... } else { ... }"},
    {"else",      "keyword", "else branch of if"},
    {"while",     "keyword", "while (cond) { ... } — loop while condition is true"},
    {"for",       "keyword", "for x in list { ... } — iterate over list items"},
    {"in",        "keyword", "used with for"},
    {"return",    "keyword", "return value — exit function with a result"},
    {"true",      "keyword", "boolean literal true"},
    {"false",     "keyword", "boolean literal false"},
    {"null",      "keyword", "null literal"},
    {"import",    "keyword", "import spl.<lib> to <package>, <file> — import a baked-in library"},
    {"to",        "keyword", "used in import statements"},
    {"print",     "function", "print(a, b, ...) — print values without newline"},
    {"println",   "function", "println(a, b, ...) — print values with newline"},
    {"len",       "function", "len(x) — length of a string, list or map"},
    {"num",       "function", "num(x) — convert to a number"},
    {"str",       "function", "str(x) — convert any value to a string"},
    /* namespaces */
    {"str",       "namespace", "str.* — string helpers: upper lower trim split join contains starts_with ends_with replace substr index_of repeat count len"},
    {"math",      "namespace", "math.* — sin cos tan sqrt pow abs floor ceil round min max clamp rand randint sign log exp hypot + PI, E"},
    {"list",      "namespace", "list.* — len push pop reverse contains index_of sort slice first last"},
    {"map",       "namespace", "map.* — keys values has del"},
    {"time",      "namespace", "time.* — now now_ms sleep format"},
    {"fs",        "namespace", "fs.* — exists read write append remove"},
    {"sys",       "namespace", "sys.* — exit args env"},
    {"spl",       "namespace", "spl.* — baked-in libraries (require import): colors backgrounds animations icons audio net storage crypto charts"},
    {"df",        "namespace", "df.* — GUI widgets: Window Button Label Input Box Row Col Slider Check Canvas Textarea Dropdown Progress Tabs Modal Alert"},
    /* widgets */
    {"Window",    "widget", "df.Window(title, w, h) — create a window"},
    {"Button",    "widget", "df.Button(text, callback) — button; callback fired on click"},
    {"Label",     "widget", "df.Label(text) — static text; .set_text(s)"},
    {"Input",     "widget", "df.Input(placeholder) — text input; .get_text()"},
    {"Box",       "widget", "df.Box() — container"},
    {"Row",       "widget", "df.Row() — horizontal container"},
    {"Col",       "widget", "df.Col() — vertical container"},
    {"Slider",    "widget", "df.Slider(min, max) — slider"},
    {"Check",     "widget", "df.Check(text) — checkbox"},
    {"Canvas",    "widget", "df.Canvas(w, h) — drawing surface"},
    {"Textarea",  "widget", "df.Textarea(text) — multi-line text"},
    {"Dropdown",  "widget", "df.Dropdown(items) — dropdown list"},
    {"Progress",  "widget", "df.Progress(value, max) — progress bar"},
    {"Tabs",      "widget", "df.Tabs() — tabbed container"},
    {"Modal",     "widget", "df.Modal(title) — modal dialog"},
    {"Alert",     "widget", "df.Alert(message) — alert dialog"},
    /* spl.* libraries */
    {"colors",    "library", "spl.colors — hex(r,g,b), lighten(color, amt), darken(color, amt). Requires: import spl.colors to <pkg>, <file>"},
    {"backgrounds","library", "spl.backgrounds — background presets. Requires import"},
    {"animations","library", "spl.animations — animation helpers. Requires import"},
    {"icons",     "library", "spl.icons — icon set. Requires import"},
    {"audio",     "library", "spl.audio — audio playback. Requires import"},
    {"net",       "library", "spl.net — networking. Requires import"},
    {"storage",   "library", "spl.storage — persistent storage. Requires import"},
    {"crypto",    "library", "spl.crypto — hashing/encryption. Requires import"},
    {"charts",    "library", "spl.charts — chart widgets. Requires import"},
    {NULL, NULL, NULL}
};

const SplSymbolInfo *spl_symbols(int *count) { *count = (int)(sizeof(g_symbols) / sizeof(g_symbols[0])) - 1; return g_symbols; }
const SplSymbolInfo *spl_lookup_symbol(const char *name) {
    for (int i = 0; g_symbols[i].name; i++)
        if (!strcmp(g_symbols[i].name, name)) return &g_symbols[i];
    return NULL;
}
const SplSymbolInfo *spl_lookup_ns(const char *name) {
    for (int i = 0; g_symbols[i].name; i++)
        if (!strcmp(g_symbols[i].name, name) && !strcmp(g_symbols[i].kind, "namespace"))
            return &g_symbols[i];
    return NULL;
}
