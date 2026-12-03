#define _POSIX_C_SOURCE 200809L
#include "cli.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static int ensure_dir(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            return 0;
        }
        fprintf(stderr, "spl: '%s' exists and is not a directory\n", path);
        return -1;
    }
    if (mkdir(path, 0755) != 0) {
        fprintf(stderr, "spl: failed to create directory '%s': %s\n",
                path, strerror(errno));
        return -1;
    }
    return 0;
}

static int file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

void spl_cli_print_version(void) {
    printf("spl %s\n", SPL_VERSION);
}

void spl_cli_print_help(void) {
    printf("\033[1;36mSPL\033[0m — Simple Programming Language \033[2m(%s)\033[0m\n\n", SPL_VERSION);
    printf("\033[1;33mCLI Commands:\033[0m\n");
    printf("  \033[32mspl init [dir]\033[0m                   Initialize a new SPL project (alias: initialize)\n");
    printf("  \033[32mspl <file.spl> [args...]\033[0m         Run an SPL script (or ./file.spl via shebang)\n");
    printf("  \033[32mspl <file.spl> --debug --coord\033[0m   Run with interactive coordinate picker\n");
    printf("  \033[32mspl run [args...]\033[0m                Run main.spl in the current project\n");
    printf("  \033[32mspl --update-spl-core\033[0m            Update SPL core metadata and binaries\n");
    printf("  \033[32mspl --help, -h\033[0m                   Show this quick-reference\n");
    printf("  \033[32mspl --version, -v\033[0m                Show version information\n\n");
    printf("\033[1;33mSyntax Quick-Reference:\033[0m\n");
    printf("  \033[36mpackage=(\"pack.age.app\")\033[0m         Declare package name on Line 1\n");
    printf("  \033[36m##( comment )\033[0m                    Inline or nested multi-line comment\n");
    printf("  \033[36mdf.Window(\"Title\", 640, 480)\033[0m     Create a native GUI window\n");
    printf("  \033[36mimport spl.<lib> to pkg, file {spl.<lib> { import }\033[0m  Import baked-in libs\n");
}

int spl_cli_initialize(const char *dir) {
    char json_path[1024];
    char main_path[1024];
    const char *target = (dir && dir[0] != '\0') ? dir : ".";

    if (strcmp(target, ".") != 0) {
        if (ensure_dir(target) != 0) {
            return 1;
        }
    }

    snprintf(json_path, sizeof(json_path), "%s/spl.json", target);
    snprintf(main_path, sizeof(main_path), "%s/main.spl", target);

    if (!file_exists(json_path)) {
        FILE *f = fopen(json_path, "w");
        if (!f) {
            fprintf(stderr, "spl: failed to create '%s': %s\n",
                    json_path, strerror(errno));
            return 1;
        }
        fprintf(f, "{\n");
        fprintf(f, "  \"name\": \"spl-app\",\n");
        fprintf(f, "  \"version\": \"0.1.0\",\n");
        fprintf(f, "  \"entry\": \"main.spl\"\n");
        fprintf(f, "}\n");
        fclose(f);
    }

    if (!file_exists(main_path)) {
        FILE *f = fopen(main_path, "w");
        if (!f) {
            fprintf(stderr, "spl: failed to create '%s': %s\n",
                    main_path, strerror(errno));
            return 1;
        }
        fprintf(f, "package=(\"pack.age.app\")\n");
        fprintf(f, "##( Line 1: package=(\"pack.age.app\") for cross-file calls )\n");
        fprintf(f, "window = spl.Window\n");
        fprintf(f, "button = spl.Button\n\n");
        fprintf(f, "win = window(\"My SPL App\", 640, 480)\n");
        fprintf(f, "btn = button(\"Click Me\", -> {\n");
        fprintf(f, "    println(\"Hello from SPL!\")\n");
        fprintf(f, "})\n");
        fprintf(f, "win.add(btn)\n");
        fprintf(f, "win.show()\n");
        fclose(f);
        chmod(main_path, 0755);
    }

    printf("Initialized SPL project in %s\n", target);
    printf("  created %s\n", json_path);
    printf("  created %s\n", main_path);
    printf("Run 'spl run' to execute main.spl.\n");
    return 0;
}

static int update_spl_json_preserving(const char *path, const char *version, const char *timestamp) {
    FILE *in = fopen(path, "r");
    if (!in) {
        fprintf(stderr, "spl: failed to read '%s': %s\n", path, strerror(errno));
        return 1;
    }

    char *lines[256];
    int nlines = 0;
    char buf[1024];
    while (nlines < 256 && fgets(buf, sizeof(buf), in)) {
        /* Skip existing spl_core_version / updated_at lines so we replace them cleanly */
        if (strstr(buf, "\"spl_core_version\"") != NULL ||
            strstr(buf, "\"updated_at\"") != NULL) {
            continue;
        }
        size_t len = strlen(buf);
        char *copy = malloc(len + 1);
        if (!copy) {
            fclose(in);
            for (int i = 0; i < nlines; i++) free(lines[i]);
            return 1;
        }
        memcpy(copy, buf, len + 1);
        lines[nlines++] = copy;
    }
    fclose(in);

    /* Find the last '}' line */
    int close_idx = -1;
    for (int i = nlines - 1; i >= 0; i--) {
        if (strchr(lines[i], '}') != NULL) {
            close_idx = i;
            break;
        }
    }

    FILE *out = fopen(path, "w");
    if (!out) {
        fprintf(stderr, "spl: failed to write '%s': %s\n", path, strerror(errno));
        for (int i = 0; i < nlines; i++) free(lines[i]);
        return 1;
    }

    int limit = (close_idx >= 0) ? close_idx : nlines;
    for (int i = 0; i < limit; i++) {
        /* Ensure the last property before our new fields has a trailing comma */
        if (i == limit - 1) {
            size_t len = strlen(lines[i]);
            while (len > 0 && (lines[i][len - 1] == '\n' || lines[i][len - 1] == '\r' ||
                               lines[i][len - 1] == ' ' || lines[i][len - 1] == '\t')) {
                len--;
            }
            if (len > 0 && lines[i][len - 1] != ',' && lines[i][len - 1] != '{') {
                fwrite(lines[i], 1, len, out);
                fprintf(out, ",\n");
                continue;
            }
        }
        fputs(lines[i], out);
    }

    fprintf(out, "  \"spl_core_version\": \"%s\",\n", version);
    fprintf(out, "  \"updated_at\": \"%s\"\n", timestamp);
    if (close_idx >= 0) {
        fputs(lines[close_idx], out);
    } else {
        fprintf(out, "}\n");
    }

    fclose(out);
    for (int i = 0; i < nlines; i++) free(lines[i]);
    return 0;
}

int spl_cli_update_core(void) {
    int updated = 0;
    time_t now = time(NULL);
    struct tm tm_utc;
    char timestamp[64];

    gmtime_r(&now, &tm_utc);
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);

    if (file_exists("spl.json")) {
        if (update_spl_json_preserving("spl.json", SPL_VERSION, timestamp) != 0) {
            return 1;
        }
        printf("Updated spl.json (spl_core_version=%s, updated_at=%s)\n",
               SPL_VERSION, timestamp);
        updated = 1;
    }

    if (file_exists("Makefile") && file_exists("src/main.c")) {
        printf("Rebuilding SPL core (bin/spl)...\n");
        if (system("make >/dev/null 2>&1") == 0) {
            printf("  bin/spl is up to date (%s)\n", SPL_VERSION);
            updated = 1;
        } else {
            fprintf(stderr, "spl: warning: failed to rebuild bin/spl\n");
        }
        if (file_exists("lsp/Makefile")) {
            printf("Rebuilding SPL LSP (bin/spl-lsp)...\n");
            if (system("make -C lsp >/dev/null 2>&1") == 0) {
                printf("  bin/spl-lsp is up to date\n");
                updated = 1;
            } else {
                fprintf(stderr, "spl: warning: failed to rebuild bin/spl-lsp\n");
            }
        }
    }

    if (!updated) {
        fprintf(stderr, "spl: not in an SPL project (no spl.json found). Run 'spl initialize' first.\n");
        return 1;
    }

    printf("SPL core update complete.\n");
    return 0;
}

int spl_cli_run(int argc, char **argv, spl_eval_file_fn eval_file) {
    if (argc < 2) {
        spl_cli_print_help();
        return 0;
    }

    const char *cmd = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--debug") == 0 || strcmp(argv[i], "--coord") == 0) {
            continue;
        }
        cmd = argv[i];
        break;
    }
    if (!cmd) {
        spl_cli_print_help();
        return 0;
    }

    if (strcmp(cmd, "--help") == 0 || strcmp(cmd, "-h") == 0) {
        spl_cli_print_help();
        return 0;
    }

    if (strcmp(cmd, "--version") == 0 || strcmp(cmd, "-v") == 0) {
        spl_cli_print_version();
        return 0;
    }

    if (strcmp(cmd, "--update-spl-core") == 0) {
        return spl_cli_update_core();
    }

    if (strcmp(cmd, "initialize") == 0 || strcmp(cmd, "init") == 0) {
        const char *dir = (argc >= 3) ? argv[2] : ".";
        return spl_cli_initialize(dir);
    }

    if (strcmp(cmd, "run") == 0) {
        if (!file_exists("main.spl")) {
            fprintf(stderr, "spl: 'main.spl' not found. Run 'spl initialize' first.\n");
            return 1;
        }
        if (!eval_file) {
            fprintf(stderr, "spl: internal error: no evaluator registered\n");
            return 1;
        }
        return eval_file("main.spl", argc - 1, argv + 1);
    }

    if (!eval_file) {
        fprintf(stderr, "spl: internal error: no evaluator registered\n");
        return 1;
    }
    return eval_file(cmd, argc - 1, argv + 1);
}
