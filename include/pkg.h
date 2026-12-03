#ifndef SPL_PKG_H
#define SPL_PKG_H

#include "ast.h"
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SPL_FILE_APP = 0,       /* .spl  — Standard SPL app/module (spl.<name>.<tag>) */
    SPL_FILE_VIEW,          /* .splv — SPL View: declarative UI layout & pos(x, y) (splv.<name>.<tag>) */
    SPL_FILE_STYLE,         /* .spls — SPL Style: reusable theme/color/font tokens (spls.<name>.<tag>) */
    SPL_FILE_COMPONENT      /* .splc — SPL Component: reusable custom widget (splc.<name>.<tag>) */
} SplFileKind;

typedef struct {
    char *file_id;       /* Line 1: spl.<filename>.<tag> / splv. / spls. / splc. */
    char *package_name;  /* Line 2: <packagename>, e.g. pack.age.fun */
    char *file_path;     /* Path to the .spl/.splv/.spls/.splc file */
    SplFileKind kind;    /* File kind based on extension / header prefix */
    char **symbols;      /* Exported `df` function names */
    size_t symbol_count;
    size_t symbol_cap;
} SplPkgEntry;

typedef struct {
    SplPkgEntry *entries;
    size_t count;
    size_t capacity;
} SplPkgTable;

/* Initialize an empty package table. */
void spl_pkg_table_init(SplPkgTable *table);

/* Free all memory owned by the package table. */
void spl_pkg_table_free(SplPkgTable *table);

/* Recursively scan `dir_path` for `.spl` files, reading Line 1
 * (`spl.<filename>.<tag>`), Line 2 (`<packagename>`), and exported `df` symbols.
 * Returns the number of entries added, or -1 on error.
 */
int spl_pkg_scan_dir(SplPkgTable *table, const char *dir_path);

/* Index a single `.spl` file into `table`.
 * Returns true if the file had a valid header and was added, false otherwise.
 */
bool spl_pkg_index_file(SplPkgTable *table, const char *file_path);

/* Find a package entry by either its `<packagename>` or `spl.<filename>.<tag>`.
 * Returns NULL if not found.
 */
const SplPkgEntry *spl_pkg_find(const SplPkgTable *table, const char *name);

/* Check whether `entry` exports a `df` symbol named `symbol_name`. */
bool spl_pkg_has_symbol(const SplPkgEntry *entry, const char *symbol_name);

/* Resolve a qualified cross-file call such as "pack.age.fun.on_press"
 * (or "spl.main.app.on_press") into its package entry and symbol name.
 * If `out_entry` is non-NULL, it receives the matching SplPkgEntry.
 * If `out_symbol` is non-NULL, it receives a pointer to the symbol substring
 * within `qualified_call` (after the final '.').
 * Returns true if both the package and exported symbol exist.
 */
bool spl_pkg_resolve_call(const SplPkgTable *table,
                          const char *qualified_call,
                          const SplPkgEntry **out_entry,
                          const char **out_symbol);

/* Validate AST against strictness rules for the given SplFileKind:
 * - SPL_FILE_APP (.spl): unrestricted
 * - SPL_FILE_VIEW (.splv): no while/for loops, no .show() entrypoint
 * - SPL_FILE_STYLE (.spls): only assignments/imports/literals/maps/arrays (no df, loops, if, calls)
 * - SPL_FILE_COMPONENT (.splc): no top-level Window or .show() entrypoints
 * Returns true if valid; on failure writes a message to `err` (if non-NULL) and returns false.
 */
bool spl_validate_file_rules(SplFileKind kind, const SplAstNode *ast, char *err, size_t err_cap);

#ifdef __cplusplus
}
#endif

#endif /* SPL_PKG_H */
