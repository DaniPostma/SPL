/* main.c — splc: the SPL v2 bootstrap compiler CLI.
 *
 * Usage:
 *   splc <file.spl> [args...]     run a script
 *   splc run                      run main.spl in current dir
 *   splc --help | --version
 *
 * Structural rules implemented:
 *   - 3-line file header (spl.<file>.<tag> / package / aliases)
 *   - import spl.<lib> to <package>, <filename>  (+ activation block)
 *   - cross-file package calls (dir scan)
 */
#include "spl.h"

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "spl: cannot open '%s'\n", path); exit(1); }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = xmalloc((size_t)sz + 1);
    size_t rd = fread(buf, 1, (size_t)sz, f);
    buf[rd] = 0;
    fclose(f);
    return buf;
}

static Env *g_env = NULL;

/* resolve a dotted path like "spl.Label" through nested namespace maps */
static Value *lookup_dotted(Value *ns, const char *dotted) {
    char buf[256]; size_t len = 0;
    Value *cur = ns;
    const char *seg = dotted;
    while (cur && *seg) {
        const char *dot = strchr(seg, '.');
        size_t sl = dot ? (size_t)(dot - seg) : strlen(seg);
        if (len + sl + 2 >= sizeof(buf)) return NULL;
        if (len) buf[len++] = '.';
        memcpy(buf + len, seg, sl); len += sl; buf[len] = 0;
        if (cur->t != V_MAP) return NULL;
        cur = map_get(cur, buf);
        seg = dot ? dot + 1 : seg + sl;
    }
    return cur;
}

/* parse a file, register its header (file tag / package / aliases / imports)
 * and its top-level df functions in the global package table. */
static Program *load_program(const char *path) {
    char *src = read_file(path);
    Program *p = parse_source(src, path);
    free(src);

    /* register imports first so spl.<lib> lookups are enabled during exec */
    for (int i = 0; i < p->nimports; i++) pkg_add_import(p->imports[i]->op);

    if (p->file_tag) {
        pkg_register_ns(p->file_tag);
        pkg_register_func(p->file_tag, val_null());
    }
    /* evaluate the program's top level now so its df functions land in g_env,
     * then re-register them under package / file-tag namespaces */
    SplError err;
    memset(&err, 0, sizeof(err));
    g_err = &err;

    Env *scope = env_new(g_env);

    /* aliases first: alias = spl.Widget -> bind alias before top-level runs */
    for (int i = 0; i < p->aliases->nkids; i++) {
        Node *al = p->aliases->kids[i];
        const char *alias = al->op;
        const char *wpath = al->kids[0]->op;
        Value *target = NULL;
        if (!strncmp(wpath, "spl.", 4)) {
            Value *splns = env_get(g_env, "spl");
            if (splns && splns->t == V_MAP) target = map_get(splns, wpath + 4);
        } else if (!strncmp(wpath, "df.", 3)) {
            Value *dfns = env_get(g_env, "df");
            if (dfns && dfns->t == V_MAP) target = map_get(dfns, wpath + 3);
        }
        if (!target && strchr(wpath, '.') == NULL) target = env_get(g_env, wpath);
        if (target) env_set(scope, alias, val_copy(target));
        else fprintf(stderr, "spl: warning: alias '%s = %s' — unknown target\n", alias, wpath);
    }

    /* execute top-level statements (df functions hoisted first) */
    Node *body = p->body;
    for (int i = 0; i < body->nkids; i++) {
        Node *st = body->kids[i];
        if (st->type == N_FUNCDEF) eval(st, scope, &err);
    }
    for (int i = 0; i < body->nkids; i++) {
        Node *st = body->kids[i];
        if (st->type != N_FUNCDEF) eval(st, scope, &err);
    }
    if (g_err_set) {
        fprintf(stderr, "spl: error in %s (line %d): %s\n", path, err.line, err.msg);
        exit(1);
    }

    /* register exported df functions under package and file tag */
    if (p->package || p->file_tag) {
        for (int i = 0; i < body->nkids; i++) {
            Node *st = body->kids[i];
            if (st->type != N_FUNCDEF) continue;
            Value *fn = env_get_local(scope, st->op);
            if (!fn) continue;
            if (p->package) {
                char dotted[512];
                snprintf(dotted, sizeof(dotted), "%s.%s", p->package, st->op);
                pkg_register_func(dotted, fn);
            }
            if (p->file_tag) {
                char dotted[512];
                snprintf(dotted, sizeof(dotted), "%s.%s", p->file_tag, st->op);
                pkg_register_func(dotted, fn);
            }
        }
    }

    /* alias bindings were applied before evaluation (see above) */
    (void)0;

    /* merge scope into global env so later files see earlier defs */
    for (int i = 0; i < scope->n; i++) {
        Value *existing = env_get_local(g_env, scope->keys[i]);
        if (existing) {
            val_free(existing);
            /* replace */
            for (int j = 0; j < g_env->n; j++)
                if (!strcmp(g_env->keys[j], scope->keys[i])) g_env->vals[j] = scope->vals[i];
            scope->vals[i] = val_null();   /* transferred */
        } else {
            env_set(g_env, scope->keys[i], scope->vals[i]);
            scope->vals[i] = val_null();   /* transferred */
        }
    }
    return p;
}

/* scan directory for .spl files and preload them (cross-file package calls) */
static void scan_dir(const char *dir, const char *skip) {
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "ls %s/*.spl 2>/dev/null", dir);
    FILE *ls = popen(cmd, "r");
    if (!ls) return;
    char line[1024];
    while (fgets(line, sizeof(line), ls)) {
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == ' ')) line[--l] = 0;
        if (!l) continue;
        const char *base = strrchr(line, '/');
        base = base ? base + 1 : line;
        if (skip && !strcmp(base, skip)) continue;
        load_program(line);
    }
    pclose(ls);
}

int main(int argc, char **argv) {
    pkg_init();

    if (argc < 2 || !strcmp(argv[1], "--help") || !strcmp(argv[1], "help")) {
        printf("splc — SPL v2 bootstrap compiler (pure C11)\n"
               "Usage:\n"
               "  splc <file.spl> [args...]   run a script\n"
               "  splc run                    run main.spl in current directory\n"
               "  splc --version              show version\n");
        return 0;
    }
    if (!strcmp(argv[1], "--version")) {
        printf("splc 2.0.0-bootstrap (pure C11)\n");
        return 0;
    }

    const char *path = NULL;
    if (!strcmp(argv[1], "run")) path = "main.spl";
    else path = argv[1];

    SplError err;
    memset(&err, 0, sizeof(err));
    g_err = &err;

    g_env = env_new(NULL);
    stdlib_install(g_env, &err);

    /* sys.args: everything after the script path */
    {
        Value *args = val_list();
        for (int i = 2; i < argc; i++) list_push(args, val_str(argv[i]));
        g_sys_args = args;
    }

    /* cross-file package scan (same directory), skipping the entry file */
    {
        char dirbuf[1024];
        snprintf(dirbuf, sizeof(dirbuf), "%s", path);
        char *slash = strrchr(dirbuf, '/');
        const char *base;
        if (slash) { *slash = 0; base = slash + 1; snprintf(dirbuf, sizeof(dirbuf), "%.*s", (int)(strlen(path) - strlen(base) - 1), path); }
        else { snprintf(dirbuf, sizeof(dirbuf), "."); base = path; }
        scan_dir(dirbuf[0] ? dirbuf : ".", base);
    }

    /* load & run entry file (load_program executes its top level) */
    load_program(path);
    return 0;
}
