/* value.c — runtime values, environments, package registry. Pure C11. */
#include "spl.h"

SplError *g_err = NULL;
bool g_err_set = false;

void spl_raise(const char *fmt, ...) {
    va_list ap;
    if (!g_err) return;
    va_start(ap, fmt);
    vsnprintf(g_err->msg, sizeof(g_err->msg), fmt, ap);
    va_end(ap);
    g_err_set = true;
}

/* ---------------- values ---------------- */
Value *val_new(VType t) {
    Value *v = xmalloc(sizeof(Value));
    memset(v, 0, sizeof(Value));
    v->t = t;
    return v;
}
Value *val_null(void) { return val_new(V_NULL); }
Value *val_bool(bool b) { Value *v = val_new(V_BOOL); v->b = b; return v; }
Value *val_num(double d) { Value *v = val_new(V_NUM); v->num = d; return v; }
Value *val_str(const char *s) { Value *v = val_new(V_STR); v->str = xstrdup(s); return v; }
Value *val_list(void) { return val_new(V_LIST); }
Value *val_map(void) { return val_new(V_MAP); }
Value *val_cfunc(CFunc fn, const char *name) { Value *v = val_new(V_CFUNC); v->fn = fn; v->name = xstrdup(name); return v; }

Value *val_copy(Value *src) {
    Value *v = xmalloc(sizeof(Value));
    *v = *src;
    if (src->str) v->str = xstrdup(src->str);
    if (src->name) v->name = xstrdup(src->name);
    if (src->wtype) v->wtype = xstrdup(src->wtype);
    if (src->t == V_LIST) {
        v->cap = src->n; v->n = src->n;
        v->items = xmalloc(sizeof(Value *) * (src->n ? src->n : 1));
        for (int i = 0; i < src->n; i++) v->items[i] = val_copy(src->items[i]);
    }
    if (src->t == V_MAP || src->t == V_WIDGET) {
        v->mcap = src->mn; v->mn = src->mn;
        v->keys = xmalloc(sizeof(char *) * (src->mn ? src->mn : 1));
        v->vals = xmalloc(sizeof(Value *) * (src->mn ? src->mn : 1));
        for (int i = 0; i < src->mn; i++) { v->keys[i] = xstrdup(src->keys[i]); v->vals[i] = val_copy(src->vals[i]); }
    }
    if (src->t == V_FUNC && src->params) {
        v->params = xmalloc(sizeof(char *) * (src->nparams ? src->nparams : 1));
        for (int i = 0; i < src->nparams; i++) v->params[i] = xstrdup(src->params[i]);
    }
    return v;
}

void list_push(Value *l, Value *v) {
    if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 8; l->items = xrealloc(l->items, l->cap * sizeof(Value *)); }
    l->items[l->n++] = v;
}

void map_set(Value *m, const char *k, Value *v) {
    for (int i = 0; i < m->mn; i++)
        if (!strcmp(m->keys[i], k)) { val_free(m->vals[i]); m->vals[i] = v; return; }
    if (m->mn == m->mcap) { m->mcap = m->mcap ? m->mcap * 2 : 8; m->keys = xrealloc(m->keys, m->mcap * sizeof(char *)); m->vals = xrealloc(m->vals, m->mcap * sizeof(Value *)); }
    m->keys[m->mn] = xstrdup(k);
    m->vals[m->mn] = v;
    m->mn++;
}

Value *map_get(Value *m, const char *k) {
    for (int i = 0; i < m->mn; i++)
        if (!strcmp(m->keys[i], k)) return m->vals[i];
    return NULL;
}

bool val_truthy(Value *v) {
    switch (v->t) {
    case V_NULL: return false;
    case V_BOOL: return v->b;
    case V_NUM: return v->num != 0;
    case V_STR: return v->str && v->str[0];
    default: return true;
    }
}

int val_equal(Value *a, Value *b) {
    if (a->t != b->t) {
        if ((a->t == V_NUM && b->t == V_BOOL)) return a->num == (b->b ? 1 : 0);
        if ((b->t == V_NUM && a->t == V_BOOL)) return b->num == (a->b ? 1 : 0);
        return 0;
    }
    switch (a->t) {
    case V_NULL: return 1;
    case V_BOOL: return a->b == b->b;
    case V_NUM: return a->num == b->num;
    case V_STR: return a->str && b->str && !strcmp(a->str, b->str);
    default: return a == b;
    }
}

static char *num_to_str(double d) {
    char buf[64];
    if (d == (long long)d && fabs(d) < 1e15) snprintf(buf, sizeof(buf), "%lld", (long long)d);
    else snprintf(buf, sizeof(buf), "%g", d);
    return xstrdup(buf);
}

char *val_to_string(Value *v) {
    switch (v->t) {
    case V_NULL: return xstrdup("null");
    case V_BOOL: return xstrdup(v->b ? "true" : "false");
    case V_NUM: return num_to_str(v->num);
    case V_STR: return xstrdup(v->str ? v->str : "");
    case V_LIST: {
        size_t cap = 64, len = 0; char *buf = xmalloc(cap);
        buf[len++] = '[';
        for (int i = 0; i < v->n; i++) {
            char *s = val_to_string(v->items[i]);
            size_t sl = strlen(s) + 3;
            if (len + sl >= cap) { cap *= 2; buf = xrealloc(buf, cap); }
            len += (size_t)snprintf(buf + len, sl, "%s%s", i ? ", " : "", s);
            free(s);
        }
        if (len + 2 >= cap) { cap += 2; buf = xrealloc(buf, cap); }
        buf[len++] = ']'; buf[len] = 0;
        return buf;
    }
    case V_MAP: {
        size_t cap = 64, len = 0; char *buf = xmalloc(cap);
        buf[len++] = '{';
        for (int i = 0; i < v->mn; i++) {
            char *s = val_to_string(v->vals[i]);
            size_t sl = strlen(s) + strlen(v->keys[i]) + 6;
            if (len + sl >= cap) { cap *= 2; buf = xrealloc(buf, cap); }
            len += (size_t)snprintf(buf + len, sl, "%s%s: %s", i ? ", " : "", v->keys[i], s);
            free(s);
        }
        if (len + 2 >= cap) { cap += 2; buf = xrealloc(buf, cap); }
        buf[len++] = '}'; buf[len] = 0;
        return buf;
    }
    case V_FUNC: {
        char buf[256];
        snprintf(buf, sizeof(buf), "<df %s>", v->name ? v->name : "lambda");
        return xstrdup(buf);
    }
    case V_CFUNC: {
        char buf[256];
        snprintf(buf, sizeof(buf), "<fn %s>", v->name ? v->name : "?");
        return xstrdup(buf);
    }
    case V_WIDGET: {
        char buf[256];
        snprintf(buf, sizeof(buf), "<%s widget>", v->wtype ? v->wtype : "gui");
        return xstrdup(buf);
    }
    }
    return xstrdup("?");
}

void val_free(Value *v) {
    if (!v) return;
    free(v->str);
    for (int i = 0; i < v->n; i++) val_free(v->items[i]);
    free(v->items);
    for (int i = 0; i < v->mn; i++) { free(v->keys[i]); val_free(v->vals[i]); }
    free(v->keys); free(v->vals);
    free(v->name); free(v->wtype);
    free(v->params);
    free(v);
}

/* ---------------- environment ---------------- */
Env *env_new(Env *parent) {
    Env *e = xmalloc(sizeof(Env));
    memset(e, 0, sizeof(Env));
    e->parent = parent;
    return e;
}

Value *env_get_local(Env *e, const char *k) {
    for (int i = 0; i < e->n; i++)
        if (!strcmp(e->keys[i], k)) return e->vals[i];
    return NULL;
}

Value *env_get(Env *e, const char *k) {
    for (Env *c = e; c; c = c->parent) {
        Value *v = env_get_local(c, k);
        if (v) return v;
    }
    return NULL;
}

void env_set(Env *e, const char *k, Value *v) {
    for (int i = 0; i < e->n; i++)
        if (!strcmp(e->keys[i], k)) { val_free(e->vals[i]); e->vals[i] = v; return; }
    if (e->n == e->cap) { e->cap = e->cap ? e->cap * 2 : 8; e->keys = xrealloc(e->keys, e->cap * sizeof(char *)); e->vals = xrealloc(e->vals, e->cap * sizeof(Value *)); }
    e->keys[e->n] = xstrdup(k);
    e->vals[e->n] = v;
    e->n++;
}

bool env_assign(Env *e, const char *k, Value *v) {
    for (Env *c = e; c; c = c->parent) {
        for (int i = 0; i < c->n; i++)
            if (!strcmp(c->keys[i], k)) { val_free(c->vals[i]); c->vals[i] = v; return true; }
    }
    return false;
}

/* ---------------- package registry ----------------
 * Global table of dotted names -> Value. Root segments get namespace maps.
 */
static struct { char **keys; Value **vals; int n, cap; } g_pkg = {0};
static char **g_imports = NULL; int g_nimports = 0, g_importcap = 0;

void pkg_init(void) { /* already static-initialized */ }

static Value *pkg_get_exact(const char *dotted) {
    for (int i = 0; i < g_pkg.n; i++)
        if (!strcmp(g_pkg.keys[i], dotted)) return g_pkg.vals[i];
    return NULL;
}

static void pkg_set_exact(const char *dotted, Value *v) {
    for (int i = 0; i < g_pkg.n; i++)
        if (!strcmp(g_pkg.keys[i], dotted)) { val_free(g_pkg.vals[i]); g_pkg.vals[i] = v; return; }
    if (g_pkg.n == g_pkg.cap) { g_pkg.cap = g_pkg.cap ? g_pkg.cap * 2 : 16; g_pkg.keys = xrealloc(g_pkg.keys, g_pkg.cap * sizeof(char *)); g_pkg.vals = xrealloc(g_pkg.vals, g_pkg.cap * sizeof(Value *)); }
    g_pkg.keys[g_pkg.n] = xstrdup(dotted);
    g_pkg.vals[g_pkg.n] = v;
    g_pkg.n++;
}

/* build the nested namespace maps for a dotted name root */
void pkg_register_ns(const char *root) {
    if (!pkg_get_exact(root)) pkg_set_exact(root, val_map());
}

void pkg_register_func(const char *dotted, Value *fn) {
    /* register the exact dotted path (registry owns its own copy) */
    pkg_set_exact(dotted, val_copy(fn));
    /* build nested namespace: pack.age.fun.on_press -> maps pack, pack.age, ... */
    char buf[512]; size_t len = 0;
    const char *seg = dotted;
    while (*seg) {
        const char *dot = strchr(seg, '.');
        size_t sl = dot ? (size_t)(dot - seg) : strlen(seg);
        if (len + sl + 2 >= sizeof(buf)) break;
        if (len) buf[len++] = '.';
        memcpy(buf + len, seg, sl); len += sl; buf[len] = 0;
        if (!strcmp(buf, dotted)) { seg = dot ? dot + 1 : seg + sl; continue; }  /* leaf: keep the registered fn */
        Value *m = pkg_get_exact(buf);
        if (!m || m->t != V_MAP) { m = val_map(); pkg_set_exact(buf, m); }
        seg = dot ? dot + 1 : seg + sl;
    }
    /* insert leaf function into its parent namespace map */
    char parent[512], leaf[256];
    const char *ld = strrchr(dotted, '.');
    if (ld) {
        size_t pl = (size_t)(ld - dotted);
        memcpy(parent, dotted, pl); parent[pl] = 0;
        snprintf(leaf, sizeof(leaf), "%s", ld + 1);
        Value *m = pkg_get_exact(parent);
        if (m && m->t == V_MAP) map_set(m, leaf, val_copy(fn));
    }
}

Value *pkg_lookup(const char *dotted) { return pkg_get_exact(dotted); }

void pkg_add_import(const char *lib) {
    for (int i = 0; i < g_nimports; i++)
        if (!strcmp(g_imports[i], lib)) return;
    if (g_nimports == g_importcap) { g_importcap = g_importcap ? g_importcap * 2 : 8; g_imports = xrealloc(g_imports, g_importcap * sizeof(char *)); }
    g_imports[g_nimports++] = xstrdup(lib);
}

bool pkg_is_imported(const char *lib) {
    for (int i = 0; i < g_nimports; i++)
        if (!strcmp(g_imports[i], lib)) return true;
    return false;
}

Value *pkg_root(const char *root) { return pkg_get_exact(root); }
