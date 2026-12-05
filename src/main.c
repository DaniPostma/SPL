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
static Program *load_program_preload(const char *path, bool preload) {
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

    /* execute top-level statements (df functions hoisted first).
     * In preload mode (directory scan) only df definitions and aliases are
     * evaluated — no side-effectful statements from neighboring files. */
    Node *body = p->body;
    for (int i = 0; i < body->nkids; i++) {
        Node *st = body->kids[i];
        if (st->type == N_FUNCDEF) eval(st, scope, &err);
    }
    if (!preload) {
        for (int i = 0; i < body->nkids; i++) {
            Node *st = body->kids[i];
            if (st->type != N_FUNCDEF) eval(st, scope, &err);
        }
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
        load_program_preload(line, true);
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

/* ================= CLI: --tokens / --check / init / selfhost ================= */

static const char *tok_name(TokType t) {
    switch (t) {
    case T_EOF: return "eof";    case T_IDENT: return "ident";
    case T_NUMBER: return "num"; case T_STRING: return "str";
    case T_LPAREN: return "(";   case T_RPAREN: return ")";
    case T_LBRACE: return "{";   case T_RBRACE: return "}";
    case T_LBRACKET: return "["; case T_RBRACKET: return "]";
    case T_COMMA: return ",";    case T_COLON: return ":";
    case T_DOT: return ".";      case T_ARROW: return "->";
    case T_PLUS: return "+";     case T_MINUS: return "-";
    case T_STAR: return "*";     case T_SLASH: return "/";
    case T_PERCENT: return "%";
    case T_PLUSEQ: return "+=";  case T_MINUSEQ: return "-=";
    case T_EQ: return "=";       case T_EQEQ: return "==";
    case T_NEQ: return "!=";     case T_LT: return "<";
    case T_LE: return "<=";      case T_GT: return ">";
    case T_GE: return ">=";      case T_AND: return "&&";
    case T_OR: return "||";      case T_NOT: return "!";
    case T_KW_DF: return "df";       case T_KW_IF: return "if";
    case T_KW_ELSE: return "else";   case T_KW_WHILE: return "while";
    case T_KW_FOR: return "for";     case T_KW_IN: return "in";
    case T_KW_RETURN: return "return";
    case T_KW_TRUE: return "true";   case T_KW_FALSE: return "false";
    case T_KW_NULL: return "null";
    case T_KW_IMPORT: return "import"; case T_KW_TO: return "to";
    }
    return "?";
}

static int cli_tokens(const char *path) {
    char *src = read_file(path);
    Lexer lx; lx.src = src; lx.pos = 0; lx.line = 1;
    Token *toks = lex_all(&lx);
    for (int i = 0; toks[i].type != T_EOF; i++)
        printf("%4d  %-8s %s\n", toks[i].line, tok_name(toks[i].type),
               toks[i].text ? toks[i].text : (toks[i].type == T_NUMBER ? "" : ""));
    return 0;
}

static int cli_check(const char *path) {
    char *src = read_file(path);
    SplParseDiag diags[32];
    int nd = 0;
    Program *p = parse_source_ex(src, path, diags, 32, &nd);
    if (!p) { fprintf(stderr, "spl: check: parse failed\n"); return 1; }
    if (nd > 0) {
        for (int i = 0; i < nd; i++) printf("%s:%d: %s\n", path, diags[i].line, diags[i].msg);
        return 1;
    }
    printf("ok: %s parses clean\n", path);
    return 0;
}

static void write_text(const char *path, const char *content) {
    FILE *f = fopen(path, "w");
    if (!f) { fprintf(stderr, "spl: init: cannot write '%s'\n", path); exit(1); }
    fputs(content, f);
    fclose(f);
    printf("  created %s\n", path);
}

static int cli_init(const char *dir) {
    char buf[1024];
    snprintf(buf, sizeof(buf), "mkdir -p '%s'", dir);
    if (system(buf) != 0) return 1;
    char p[1100];
    snprintf(p, sizeof(p), "%s/main.spl", dir);
    char body[2048];
    const char *base = strrchr(dir, '/');
    base = base ? base + 1 : dir;
    snprintf(body, sizeof(body),
        "spl.main.%s\n"
        "pack.age.%s\n"
        "button = spl.Button\n"
        "\n"
        "##( %s — created by splc init. Run with: splc run )\n"
        "\n"
        "count = 0\n"
        "\n"
        "win = df.Window(\"%s\", 360, 220)\n"
        "win.theme(\"dark\")\n"
        "\n"
        "col = df.Col()\n"
        "label = df.Label(\"Count: 0\")\n"
        "\n"
        "btn = df.Button(\"Count up\", -> {\n"
        "    count += 1\n"
        "    label.set_text(\"Count: \" + str(count))\n"
        "})\n"
        "\n"
        "col.add(label)\n"
        "col.add(btn)\n"
        "win.add(col)\n"
        "win.show()\n", base, base, base, base);
    write_text(p, body);
    snprintf(p, sizeof(p), "%s/README.md", dir);
    write_text(p, "# SPL app\n\nRun: `splc run`\nCheck: `splc --check main.spl`\n");
    printf("spl: initialized SPL project in %s — run it with `splc run`\n", dir);
    return 0;
}

static int file_exists_p(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/* locate bootstrap/splc.spl — the SPL interpreter written in SPL */
static char *find_bootstrap(void) {
    static char buf[1024];
    const char *cands[8];
    int nc = 0;
    cands[nc++] = "bootstrap/splc.spl";
    char exedir[512] = {0};
    ssize_t rl = readlink("/proc/self/exe", exedir, sizeof(exedir) - 1);
    if (rl > 0) {
        exedir[rl] = 0;
        char *slash = strrchr(exedir, '/');
        if (slash) *slash = 0;
        snprintf(buf, sizeof(buf), "%s/../share/spl/bootstrap/splc.spl", exedir);
        cands[nc++] = buf;
        snprintf(buf, sizeof(buf), "%s/bootstrap/splc.spl", exedir);
        cands[nc++] = buf;
    }
    const char *sph = getenv("SPL_HOME");
    if (sph && *sph) { snprintf(buf, sizeof(buf), "%s/share/spl/bootstrap/splc.spl", sph); cands[nc++] = buf; }
    const char *home = getenv("HOME");
    if (home) { snprintf(buf, sizeof(buf), "%s/.local/share/spl/bootstrap/splc.spl", home); cands[nc++] = buf; }
    cands[nc++] = "/usr/local/share/spl/bootstrap/splc.spl";
    for (int i = 0; i < nc; i++)
        if (file_exists_p(cands[i])) return (char *)cands[i];
    return NULL;
}

/* run the SPL-in-SPL interpreter: splc selfhost program.spl [args...] */
static int run_file(const char *path, int argstart, int argc, char **argv);

static int cli_selfhost(int argc, char **argv) {
    char *boot = find_bootstrap();
    if (!boot) {
        fprintf(stderr, "spl: selfhost: cannot find bootstrap/splc.spl "
                        "(run `make install` or use the repo checkout)\n");
        return 1;
    }
    if (argc < 3) {
        fprintf(stderr, "usage: splc selfhost <program.spl> [args...]\n");
        return 1;
    }
    /* sys.args for the hosted program = the program path + its args */
    return run_file(boot, 2, argc, argv);
}

/* shared runner: env setup, sys.args, package scan, execute */
static int run_file(const char *path, int argstart, int argc, char **argv) {
    SplError err;
    memset(&err, 0, sizeof(err));
    g_err = &err;

    g_env = env_new(NULL);
    stdlib_install(g_env, &err);

    Value *args = val_list();
    for (int i = argstart; i < argc; i++) list_push(args, val_str(argv[i]));
    g_sys_args = args;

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

    load_program_preload(path, false);
    return 0;
}

int main(int argc, char **argv) {
    pkg_init();

    if (argc < 2 || !strcmp(argv[1], "--help") || !strcmp(argv[1], "help")) {
        printf("splc — SPL v2 bootstrap compiler (pure C11)\n"
               "Usage:\n"
               "  splc <file.spl> [args...]    run a script\n"
               "  splc run                     run main.spl in current directory\n"
               "  splc selfhost <file.spl>     run a script on the SPL-in-SPL interpreter\n"
               "  splc --check <file.spl>      parse a script, report errors, no execution\n"
               "  splc --tokens <file.spl>     dump the token stream\n"
               "  splc init [dir]              scaffold a new SPL project\n"
               "  splc --update-core           update splc + spl-lsp from GitHub\n"
               "  splc --version               show version\n");
        return 0;
    }
    if (!strcmp(argv[1], "--version")) {
        printf("splc %s (pure C11, build %s)\n", SPL_VERSION, SPL_BUILD_SHA);
        printf("spl-lsp %s\n", SPL_VERSION);
        return 0;
    }
    if (!strcmp(argv[1], "--update-core") || !strcmp(argv[1], "update"))
        return update_core();
    if (!strcmp(argv[1], "--tokens")) {
        if (argc < 3) { fprintf(stderr, "usage: splc --tokens <file.spl>\n"); return 1; }
        return cli_tokens(argv[2]);
    }
    if (!strcmp(argv[1], "--check")) {
        if (argc < 3) { fprintf(stderr, "usage: splc --check <file.spl>\n"); return 1; }
        return cli_check(argv[2]);
    }
    if (!strcmp(argv[1], "init"))
        return cli_init(argc > 2 ? argv[2] : "my-spl-app");
    if (!strcmp(argv[1], "selfhost"))
        return cli_selfhost(argc, argv);

    const char *path = NULL;
    if (!strcmp(argv[1], "run")) path = "main.spl";
    else path = argv[1];

    return run_file(path, 2, argc, argv);
}
