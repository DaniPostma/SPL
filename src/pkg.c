#define _POSIX_C_SOURCE 200809L

#include "pkg.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static char *pkg_strdup(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s);
    char *copy = malloc(len + 1);
    if (!copy) return NULL;
    memcpy(copy, s, len + 1);
    return copy;
}

static char *pkg_strndup(const char *s, size_t n) {
    if (!s) return NULL;
    char *copy = malloc(n + 1);
    if (!copy) return NULL;
    memcpy(copy, s, n);
    copy[n] = '\0';
    return copy;
}

static void trim_inplace(char *s) {
    if (!s) return;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r' ||
                       s[len - 1] == ' ' || s[len - 1] == '\t')) {
        s[--len] = '\0';
    }
    size_t start = 0;
    while (s[start] == ' ' || s[start] == '\t') {
        start++;
    }
    if (start > 0) {
        memmove(s, s + start, len - start + 1);
    }
}

static bool is_ident_start(char c) {
    return isalpha((unsigned char)c) || c == '_';
}

static bool is_ident_char(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

static bool is_valid_dotted_name(const char *s) {
    if (!s || !*s) return false;
    bool expect_ident = true;
    for (const char *p = s; *p; p++) {
        if (expect_ident) {
            if (!is_ident_start(*p)) return false;
            expect_ident = false;
        } else if (*p == '.') {
            expect_ident = true;
        } else if (!is_ident_char(*p)) {
            return false;
        }
    }
    return !expect_ident;
}

static bool has_spl_extension(const char *name) {
    if (!name) return false;
    size_t len = strlen(name);
    if (len > 4 && strcmp(name + len - 4, ".spl") == 0) return true;
    if (len > 5 && (strcmp(name + len - 5, ".splv") == 0 ||
                    strcmp(name + len - 5, ".spls") == 0 ||
                    strcmp(name + len - 5, ".splc") == 0)) {
        return true;
    }
    return false;
}

static bool detect_file_kind_from_header(const char *line1, SplFileKind *out_kind) {
    if (!line1) return false;
    if (strncmp(line1, "spl.", 4) == 0) {
        if (out_kind) *out_kind = SPL_FILE_APP;
        return true;
    }
    if (strncmp(line1, "splv.", 5) == 0) {
        if (out_kind) *out_kind = SPL_FILE_VIEW;
        return true;
    }
    if (strncmp(line1, "spls.", 5) == 0) {
        if (out_kind) *out_kind = SPL_FILE_STYLE;
        return true;
    }
    if (strncmp(line1, "splc.", 5) == 0) {
        if (out_kind) *out_kind = SPL_FILE_COMPONENT;
        return true;
    }
    return false;
}

static void entry_free(SplPkgEntry *e) {
    if (!e) return;
    free(e->file_id);
    free(e->package_name);
    free(e->file_path);
    for (size_t i = 0; i < e->symbol_count; i++) {
        free(e->symbols[i]);
    }
    free(e->symbols);
    memset(e, 0, sizeof(*e));
}

static bool entry_add_symbol(SplPkgEntry *e, const char *sym) {
    if (!e || !sym || !*sym) return false;
    for (size_t i = 0; i < e->symbol_count; i++) {
        if (strcmp(e->symbols[i], sym) == 0) {
            return true; /* already present */
        }
    }
    if (e->symbol_count == e->symbol_cap) {
        size_t new_cap = e->symbol_cap == 0 ? 8 : e->symbol_cap * 2;
        char **new_syms = realloc(e->symbols, new_cap * sizeof(char *));
        if (!new_syms) return false;
        e->symbols = new_syms;
        e->symbol_cap = new_cap;
    }
    char *copy = pkg_strdup(sym);
    if (!copy) return false;
    e->symbols[e->symbol_count++] = copy;
    return true;
}

static void scan_exported_df_symbols(FILE *fp, SplPkgEntry *entry) {
    char line[4096];
    bool in_block_comment = false;

    while (fgets(line, sizeof(line), fp) != NULL) {
        char *p = line;
        while (*p) {
            if (in_block_comment) {
                char *end = strstr(p, ")");
                if (!end) {
                    break;
                }
                p = end + 1;
                in_block_comment = false;
                continue;
            }

            while (*p == ' ' || *p == '\t') p++;
            if (*p == '\0' || *p == '\n' || *p == '\r') break;

            if (p[0] == '#' && p[1] == '#' && p[2] == '(') {
                in_block_comment = true;
                p += 3;
                continue;
            }
            if (p[0] == '#') {
                break; /* line comment */
            }

            if (strncmp(p, "df", 2) == 0 && (p[2] == ' ' || p[2] == '\t')) {
                char *q = p + 2;
                while (*q == ' ' || *q == '\t') q++;
                if (is_ident_start(*q)) {
                    char *start = q;
                    while (is_ident_char(*q)) q++;
                    size_t name_len = (size_t)(q - start);
                    while (*q == ' ' || *q == '\t') q++;
                    if (*q == '(') {
                        char *sym = pkg_strndup(start, name_len);
                        if (sym) {
                            entry_add_symbol(entry, sym);
                            free(sym);
                        }
                    }
                }
            }
            break;
        }
    }
}

void spl_pkg_table_init(SplPkgTable *table) {
    if (!table) return;
    table->entries = NULL;
    table->count = 0;
    table->capacity = 0;
}

void spl_pkg_table_free(SplPkgTable *table) {
    if (!table) return;
    for (size_t i = 0; i < table->count; i++) {
        entry_free(&table->entries[i]);
    }
    free(table->entries);
    table->entries = NULL;
    table->count = 0;
    table->capacity = 0;
}

static SplFileKind detect_file_kind_from_path(const char *file_path) {
    if (!file_path) return SPL_FILE_APP;
    size_t len = strlen(file_path);
    if (len > 5) {
        if (strcmp(file_path + len - 5, ".splv") == 0) return SPL_FILE_VIEW;
        if (strcmp(file_path + len - 5, ".spls") == 0) return SPL_FILE_STYLE;
        if (strcmp(file_path + len - 5, ".splc") == 0) return SPL_FILE_COMPONENT;
    }
    return SPL_FILE_APP;
}

static bool parse_package_directive(const char *line, char *out_pkg, size_t out_cap) {
    if (!line || !out_pkg || out_cap == 0) return false;
    if (strncmp(line, "package", 7) != 0) return false;
    const char *p = line + 7;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '=') return false;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '(') return false;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '"') return false;
    p++;
    const char *start = p;
    while (*p && *p != '"') p++;
    if (*p != '"') return false;
    size_t len = (size_t)(p - start);
    if (len == 0 || len >= out_cap) return false;
    memcpy(out_pkg, start, len);
    out_pkg[len] = '\0';
    return is_valid_dotted_name(out_pkg);
}

bool spl_pkg_index_file(SplPkgTable *table, const char *file_path) {
    if (!table || !file_path) return false;

    FILE *fp = fopen(file_path, "r");
    if (!fp) return false;

    char line1[1024];
    char line2[1024];

    if (!fgets(line1, sizeof(line1), fp)) {
        fclose(fp);
        return false;
    }
    trim_inplace(line1);

    /* Allow optional shebang on line 1 before the 2-line header. */
    if (strncmp(line1, "#!", 2) == 0) {
        if (!fgets(line1, sizeof(line1), fp)) {
            fclose(fp);
            return false;
        }
        trim_inplace(line1);
    }

    SplFileKind kind = detect_file_kind_from_path(file_path);
    char pkg_buf[1024];
    bool is_pkg_directive = parse_package_directive(line1, pkg_buf, sizeof(pkg_buf));

    SplPkgEntry entry;
    memset(&entry, 0, sizeof(entry));

    if (is_pkg_directive) {
        entry.file_id = NULL;
        entry.package_name = pkg_strdup(pkg_buf);
        entry.file_path = pkg_strdup(file_path);
        entry.kind = kind;
    } else {
        if (!detect_file_kind_from_header(line1, &kind) || !is_valid_dotted_name(line1)) {
            fclose(fp);
            return false;
        }

        if (!fgets(line2, sizeof(line2), fp)) {
            fclose(fp);
            return false;
        }
        trim_inplace(line2);

        if (!is_valid_dotted_name(line2)) {
            fclose(fp);
            return false;
        }

        entry.file_id = pkg_strdup(line1);
        entry.package_name = pkg_strdup(line2);
        entry.file_path = pkg_strdup(file_path);
        entry.kind = kind;
    }

    if (!entry.file_id || !entry.package_name || !entry.file_path) {
        entry_free(&entry);
        fclose(fp);
        return false;
    }

    scan_exported_df_symbols(fp, &entry);
    fclose(fp);

    if (table->count == table->capacity) {
        size_t new_cap = table->capacity == 0 ? 8 : table->capacity * 2;
        SplPkgEntry *new_entries = realloc(table->entries, new_cap * sizeof(SplPkgEntry));
        if (!new_entries) {
            entry_free(&entry);
            return false;
        }
        table->entries = new_entries;
        table->capacity = new_cap;
    }

    table->entries[table->count++] = entry;
    return true;
}

static int scan_dir_recursive(SplPkgTable *table, const char *dir_path) {
    DIR *dir = opendir(dir_path);
    if (!dir) return -1;

    int added = 0;
    struct dirent *de;
    while ((de = readdir(dir)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }

        size_t path_len = strlen(dir_path) + 1 + strlen(de->d_name) + 1;
        char *full_path = malloc(path_len);
        if (!full_path) continue;
        snprintf(full_path, path_len, "%s/%s", dir_path, de->d_name);

        struct stat st;
        if (stat(full_path, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                int sub = scan_dir_recursive(table, full_path);
                if (sub > 0) added += sub;
            } else if (S_ISREG(st.st_mode) && has_spl_extension(de->d_name)) {
                if (spl_pkg_index_file(table, full_path)) {
                    added++;
                }
            }
        }
        free(full_path);
    }

    closedir(dir);
    return added;
}

int spl_pkg_scan_dir(SplPkgTable *table, const char *dir_path) {
    if (!table || !dir_path) return -1;
    return scan_dir_recursive(table, dir_path);
}

const SplPkgEntry *spl_pkg_find(const SplPkgTable *table, const char *name) {
    if (!table || !name || !*name) return NULL;
    for (size_t i = 0; i < table->count; i++) {
        const SplPkgEntry *e = &table->entries[i];
        if ((e->package_name && strcmp(e->package_name, name) == 0) ||
            (e->file_id && strcmp(e->file_id, name) == 0)) {
            return e;
        }
    }
    return NULL;
}

bool spl_pkg_has_symbol(const SplPkgEntry *entry, const char *symbol_name) {
    if (!entry || !symbol_name || !*symbol_name) return false;
    for (size_t i = 0; i < entry->symbol_count; i++) {
        if (strcmp(entry->symbols[i], symbol_name) == 0) {
            return true;
        }
    }
    return false;
}

bool spl_pkg_resolve_call(const SplPkgTable *table,
                          const char *qualified_call,
                          const SplPkgEntry **out_entry,
                          const char **out_symbol) {
    if (!table || !qualified_call) return false;
    const char *last_dot = strrchr(qualified_call, '.');
    if (!last_dot || last_dot == qualified_call || *(last_dot + 1) == '\0') {
        return false;
    }

    size_t pkg_len = (size_t)(last_dot - qualified_call);
    char *pkg_name = pkg_strndup(qualified_call, pkg_len);
    if (!pkg_name) return false;

    const SplPkgEntry *entry = spl_pkg_find(table, pkg_name);
    free(pkg_name);

    if (!entry) return false;

    const char *sym = last_dot + 1;
    if (!spl_pkg_has_symbol(entry, sym)) {
        return false;
    }

    if (out_entry) *out_entry = entry;
    if (out_symbol) *out_symbol = sym;
    return true;
}

static bool validate_node_recursive(SplFileKind kind,
                                    const SplAstNode *node,
                                    int depth,
                                    char *err,
                                    size_t err_cap) {
    if (!node) return true;

    if (kind == SPL_FILE_VIEW) {
        if (node->kind == AST_WHILE || node->kind == AST_FOR) {
            if (err && err_cap > 0) {
                snprintf(err, err_cap, "Line %d: .splv (view) files cannot contain loops", node->line);
            }
            return false;
        }
        if (node->kind == AST_CALL && node->as.call.callee &&
            node->as.call.callee->kind == AST_MEMBER &&
            node->as.call.callee->as.member.property &&
            strcmp(node->as.call.callee->as.member.property, "show") == 0) {
            if (err && err_cap > 0) {
                snprintf(err, err_cap, "Line %d: .splv (view) files cannot call .show()", node->line);
            }
            return false;
        }
    } else if (kind == SPL_FILE_STYLE) {
        if (node->kind == AST_FN_DECL || node->kind == AST_WHILE ||
            node->kind == AST_FOR || node->kind == AST_IF ||
            node->kind == AST_CALL || node->kind == AST_RETURN ||
            node->kind == AST_LAMBDA) {
            if (err && err_cap > 0) {
                snprintf(err, err_cap, "Line %d: .spls (style) files only allow assignments, imports, and literals/maps/arrays", node->line);
            }
            return false;
        }
    } else if (kind == SPL_FILE_COMPONENT) {
        if (depth <= 2 && node->kind == AST_CALL && node->as.call.callee &&
            node->as.call.callee->kind == AST_MEMBER &&
            node->as.call.callee->as.member.property) {
            const char *prop = node->as.call.callee->as.member.property;
            if (strcmp(prop, "show") == 0 || strcmp(prop, "Window") == 0) {
                if (err && err_cap > 0) {
                    snprintf(err, err_cap, "Line %d: .splc (component) files cannot have top-level %s() entrypoints", node->line, prop);
                }
                return false;
            }
        }
    }

    switch (node->kind) {
        case AST_PROGRAM:
        case AST_BLOCK:
        case AST_ARRAY:
            for (size_t i = 0; i < node->as.list.count; i++) {
                if (!validate_node_recursive(kind, node->as.list.items[i], depth + 1, err, err_cap)) {
                    return false;
                }
            }
            break;
        case AST_MAP:
            for (size_t i = 0; i < node->as.map.count; i++) {
                if (!validate_node_recursive(kind, node->as.map.keys[i], depth + 1, err, err_cap) ||
                    !validate_node_recursive(kind, node->as.map.values[i], depth + 1, err, err_cap)) {
                    return false;
                }
            }
            break;
        case AST_UNARY:
            return validate_node_recursive(kind, node->as.unary.operand, depth + 1, err, err_cap);
        case AST_BINARY:
            return validate_node_recursive(kind, node->as.binary.left, depth + 1, err, err_cap) &&
                   validate_node_recursive(kind, node->as.binary.right, depth + 1, err, err_cap);
        case AST_CALL:
            if (!validate_node_recursive(kind, node->as.call.callee, depth + 1, err, err_cap)) return false;
            for (size_t i = 0; i < node->as.call.args.count; i++) {
                if (!validate_node_recursive(kind, node->as.call.args.items[i], depth + 1, err, err_cap)) {
                    return false;
                }
            }
            break;
        case AST_MEMBER:
            return validate_node_recursive(kind, node->as.member.object, depth + 1, err, err_cap);
        case AST_INDEX:
            return validate_node_recursive(kind, node->as.index.object, depth + 1, err, err_cap) &&
                   validate_node_recursive(kind, node->as.index.index, depth + 1, err, err_cap);
        case AST_ASSIGN:
            return validate_node_recursive(kind, node->as.assign.target, depth + 1, err, err_cap) &&
                   validate_node_recursive(kind, node->as.assign.value, depth + 1, err, err_cap);
        case AST_EXPR_STMT:
            return validate_node_recursive(kind, node->as.expr_stmt.expr, depth + 1, err, err_cap);
        case AST_VAR_DECL:
            return validate_node_recursive(kind, node->as.assign.target, depth + 1, err, err_cap) &&
                   validate_node_recursive(kind, node->as.assign.value, depth + 1, err, err_cap);
        case AST_FN_DECL:
            return validate_node_recursive(kind, node->as.fn_decl.body, depth + 1, err, err_cap);
        case AST_LAMBDA:
            return validate_node_recursive(kind, node->as.lambda.body, depth + 1, err, err_cap);
        case AST_IF:
            return validate_node_recursive(kind, node->as.if_stmt.cond, depth + 1, err, err_cap) &&
                   validate_node_recursive(kind, node->as.if_stmt.then_branch, depth + 1, err, err_cap) &&
                   validate_node_recursive(kind, node->as.if_stmt.else_branch, depth + 1, err, err_cap);
        case AST_WHILE:
            return validate_node_recursive(kind, node->as.while_stmt.cond, depth + 1, err, err_cap) &&
                   validate_node_recursive(kind, node->as.while_stmt.body, depth + 1, err, err_cap);
        case AST_FOR:
            return validate_node_recursive(kind, node->as.for_stmt.iterable, depth + 1, err, err_cap) &&
                   validate_node_recursive(kind, node->as.for_stmt.body, depth + 1, err, err_cap);
        case AST_RETURN:
            return validate_node_recursive(kind, node->as.ret.value, depth + 1, err, err_cap);
        default:
            break;
    }

    return true;
}

bool spl_validate_file_rules(SplFileKind kind, const SplAstNode *ast, char *err, size_t err_cap) {
    if (kind == SPL_FILE_APP || !ast) {
        return true;
    }
    return validate_node_recursive(kind, ast, 0, err, err_cap);
}
