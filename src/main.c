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
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <stdarg.h>

#ifndef SPL_BUILD_SHA
#define SPL_BUILD_SHA "unknown"
#endif

#define SPL_VERSION "2.0.0-bootstrap"
#define SPL_REPO_URL "https://github.com/DaniPostma/SPL.git"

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

/* ================= --update-core =================
 * Self-updater: fetches the latest toolchain from GitHub, rebuilds it and
 * installs splc + spl-lsp. Pure C11 — shells out to git/make/cp like scan_dir
 * shells out to ls.
 *
 *   cache:  $SPL_CORE (or $HOME/.spl/core)  — shallow clone of the repo
 *   build:  make -C <cache> clean all
 *   install: <cache>/bin/{splc,spl-lsp} -> $SPL_HOME or /usr/local/bin or ~/.local/bin
 */
static int run_cmd(const char *fmt, ...) {
    char cmd[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof(cmd), fmt, ap);
    va_end(ap);
    return system(cmd);
}

static int copy_file(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    if (!in) return -1;
    FILE *out = fopen(dst, "wb");
    if (!out) { fclose(in); return -1; }
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) fwrite(buf, 1, n, out);
    fclose(in);
    fclose(out);
    chmod(dst, 0755);
    return 0;
}

static int update_core(void) {
    const char *cache = getenv("SPL_CORE");
    char cachedir[1024];
    if (cache && *cache) {
        snprintf(cachedir, sizeof(cachedir), "%s", cache);
    } else {
        const char *home = getenv("HOME");
        if (!home) { fprintf(stderr, "spl: update: no HOME set\n"); return 1; }
        snprintf(cachedir, sizeof(cachedir), "%s/.spl/core", home);
    }

    printf("spl: update — fetching core from %s\n", SPL_REPO_URL);

    /* clone or pull the cache repo */
    struct stat st;
    if (stat(cachedir, &st) == 0 && S_ISDIR(st.st_mode)) {
        char gitdir[1024];
        snprintf(gitdir, sizeof(gitdir), "%s/.git", cachedir);
        if (stat(gitdir, &st) == 0) {
            printf("spl: update — pulling %s\n", cachedir);
            if (run_cmd("git -C '%s' fetch --depth 1 origin master && git -C '%s' reset --hard origin/master", cachedir, cachedir) != 0) {
                fprintf(stderr, "spl: update: git fetch failed (network?)\n");
                return 1;
            }
        } else {
            printf("spl: update — re-cloning %s\n", cachedir);
            if (run_cmd("rm -rf '%s' && git clone --depth 1 '%s' '%s'", cachedir, SPL_REPO_URL, cachedir) != 0) {
                fprintf(stderr, "spl: update: git clone failed\n");
                return 1;
            }
        }
    } else {
        printf("spl: update — cloning into %s\n", cachedir);
        if (run_cmd("mkdir -p '%s' && git clone --depth 1 '%s' '%s'", cachedir, SPL_REPO_URL, cachedir) != 0) {
            fprintf(stderr, "spl: update: git clone failed (is git installed?)\n");
            return 1;
        }
    }

    /* rebuild */
    printf("spl: update — building (this needs a C compiler)...\n");
    if (run_cmd("make -C '%s' clean all", cachedir) != 0) {
        fprintf(stderr, "spl: update: build failed\n");
        return 1;
    }

    /* install: prefer $SPL_HOME, then a writable /usr/local/bin, then ~/.local/bin */
    char bindir[1024];
    const char *sph = getenv("SPL_HOME");
    if (sph && *sph) {
        snprintf(bindir, sizeof(bindir), "%s", sph);
        run_cmd("mkdir -p '%s'", bindir);
    } else if (access("/usr/local/bin", W_OK) == 0) {
        snprintf(bindir, sizeof(bindir), "/usr/local/bin");
    } else {
        const char *home = getenv("HOME");
        snprintf(bindir, sizeof(bindir), "%s/.local/bin", home ? home : ".");
        run_cmd("mkdir -p '%s'", bindir);
        fprintf(stderr, "spl: update: /usr/local/bin not writable — installed to %s (make sure it is on your PATH)\n", bindir);
    }

    char src[1024], dst[1024];
    snprintf(src, sizeof(src), "%s/bin/splc", cachedir);
    snprintf(dst, sizeof(dst), "%s/splc", bindir);
    if (copy_file(src, dst) != 0) { fprintf(stderr, "spl: update: cannot install splc\n"); return 1; }
    snprintf(src, sizeof(src), "%s/bin/spl-lsp", cachedir);
    snprintf(dst, sizeof(dst), "%s/spl-lsp", bindir);
    if (copy_file(src, dst) != 0) { fprintf(stderr, "spl: update: cannot install spl-lsp\n"); return 1; }

    printf("spl: update — done. installed to %s\n", bindir);

    /* keep Zed's copy of the extension in sync with the toolchain */
    {
        const char *home = getenv("HOME");
        const char *extdirs[] = {
            "%s/.local/share/zed/extensions/work",
            "%s/Library/Application Support/Zed/extensions/work"
        };
        for (size_t i = 0; i < sizeof(extdirs) / sizeof(extdirs[0]); i++) {
            char extroot[1024], extdst[1064];
            snprintf(extroot, sizeof(extroot), extdirs[i], home ? home : "");
            if (access(extroot, F_OK) == 0) {
                snprintf(extdst, sizeof(extdst), "%s/spl", extroot);
                run_cmd("rm -rf '%s' && cp -R '%s/zed-spl' '%s'", extdst, cachedir, extdst);
                printf("spl: update — Zed extension refreshed (%s)\n", extdst);
            }
        }
    }
    run_cmd("'%s/splc' --version", bindir);
    return 0;
}

int main(int argc, char **argv) {
    pkg_init();

    if (argc < 2 || !strcmp(argv[1], "--help") || !strcmp(argv[1], "help")) {
        printf("splc — SPL v2 bootstrap compiler (pure C11)\n"
               "Usage:\n"
               "  splc <file.spl> [args...]   run a script\n"
               "  splc run                    run main.spl in current directory\n"
               "  splc --update-core          update splc + spl-lsp from GitHub\n"
               "  splc --version              show version\n");
        return 0;
    }
    if (!strcmp(argv[1], "--version")) {
        printf("splc %s (pure C11, build %s)\n", SPL_VERSION, SPL_BUILD_SHA);
        printf("spl-lsp %s\n", SPL_VERSION);
        return 0;
    }
    if (!strcmp(argv[1], "--update-core") || !strcmp(argv[1], "update"))
        return update_core();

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
