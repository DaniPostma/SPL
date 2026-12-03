#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "coord_debug.h"
#include "gui.h"
#include "parser.h"
#include "pkg.h"
#include "stdlib_spl.h"
#include "vm.h"

#define TEST(name)                                                              \
    do {                                                                        \
        printf("  [TEST] %s... ", #name);                                       \
        fflush(stdout);                                                         \
        test_##name();                                                          \
        printf("PASS\n");                                                       \
    } while (0)

static void write_file_str(const char *path, const char *content) {
    FILE *f = fopen(path, "w");
    assert(f != NULL);
    fputs(content, f);
    fclose(f);
}

static void test_pkg_three_line_header_and_resolution(void) {
    char tmpdir[] = "/tmp/spl_pkg_test_XXXXXX";
    assert(mkdtemp(tmpdir) != NULL);

    char main_path[512];
    char handlers_path[512];
    snprintf(main_path, sizeof(main_path), "%s/main.spl", tmpdir);
    snprintf(handlers_path, sizeof(handlers_path), "%s/handlers.spl", tmpdir);

    write_file_str(main_path,
        "spl.main.app\n"
        "pack.age.app\n"
        "button = spl.Button\n"
        "df start() {\n"
        "  return 1\n"
        "}\n");

    write_file_str(handlers_path,
        "spl.handlers.core\n"
        "pack.age.fun\n"
        "button = spl.Button\n"
        "df on_press() {\n"
        "  return 42\n"
        "}\n");

    SplPkgTable table;
    spl_pkg_table_init(&table);
    int n = spl_pkg_scan_dir(&table, tmpdir);
    assert(n == 2);

    const SplPkgEntry *e1 = spl_pkg_find(&table, "pack.age.fun");
    assert(e1 != NULL);
    assert(strcmp(e1->file_id, "spl.handlers.core") == 0);
    assert(strcmp(e1->package_name, "pack.age.fun") == 0);
    assert(spl_pkg_has_symbol(e1, "on_press"));

    const SplPkgEntry *e2 = spl_pkg_find(&table, "spl.main.app");
    assert(e2 != NULL);
    assert(strcmp(e2->package_name, "pack.age.app") == 0);
    assert(spl_pkg_has_symbol(e2, "start"));

    const SplPkgEntry *resolved_entry = NULL;
    const char *resolved_sym = NULL;
    assert(spl_pkg_resolve_call(&table, "pack.age.fun.on_press", &resolved_entry, &resolved_sym));
    assert(resolved_entry == e1);
    assert(strcmp(resolved_sym, "on_press") == 0);

    assert(spl_pkg_resolve_call(&table, "spl.handlers.core.on_press", &resolved_entry, &resolved_sym));
    assert(resolved_entry == e1);
    assert(strcmp(resolved_sym, "on_press") == 0);

    assert(!spl_pkg_resolve_call(&table, "pack.age.fun.missing", &resolved_entry, &resolved_sym));

    spl_pkg_table_free(&table);
    unlink(main_path);
    unlink(handlers_path);
    rmdir(tmpdir);
}

static void test_vm_cross_file_package_calls_and_spl_alias(void) {
    char tmpdir[] = "/tmp/spl_vm_pkg_XXXXXX";
    assert(mkdtemp(tmpdir) != NULL);

    char main_path[512];
    char handlers_path[512];
    snprintf(main_path, sizeof(main_path), "%s/main.spl", tmpdir);
    snprintf(handlers_path, sizeof(handlers_path), "%s/handlers.spl", tmpdir);

    write_file_str(handlers_path,
        "spl.handlers.core\n"
        "pack.age.fun\n"
        "button = spl.Button\n"
        "df on_press() {\n"
        "  return 99\n"
        "}\n");

    write_file_str(main_path,
        "spl.main.app\n"
        "pack.age.app\n"
        "button = spl.Button\n"
        "btn = button(\"Go\", -> { return pack.age.fun.on_press() })\n"
        "btn.pos(100, 200)\n"
        "res = pack.age.fun.on_press()\n"
        "res\n");

    gui_set_headless(true);
    SplVM *vm = spl_vm_new();
    spl_stdlib_register(vm);
    spl_gui_register(vm);

    SplValue out = spl_val_null();
    int rc = spl_eval_file(vm, main_path, &out);
    assert(rc == 0);
    assert(!spl_vm_had_error(vm));
    assert(out.type == VAL_INT);
    assert(out.as.int_val == 99);

    spl_val_release(out);
    spl_vm_free(vm);

    unlink(main_path);
    unlink(handlers_path);
    rmdir(tmpdir);
}

static void test_coord_debug_headless_picker_and_nudge(void) {
    coord_debug_init();
    coord_debug_set_enabled(true);
    coord_debug_set_headless(true);

    assert(coord_debug_is_enabled());
    assert(coord_debug_is_headless());

    /* Left-click copies pos(x, y) and shows overlay */
    assert(coord_debug_handle_left_click(120, 80, 1));
    assert(coord_debug_is_overlay_visible());
    assert(coord_debug_x() == 120);
    assert(coord_debug_y() == 80);
    assert(strcmp(coord_debug_last_snippet(), "pos(120, 80)") == 0);

    /* Right-click locks target widget/point for 1px arrow-key nudging */
    assert(coord_debug_handle_right_click(120, 80, 7));
    assert(coord_debug_is_locked());
    assert(coord_debug_target_widget() == 7);

    assert(coord_debug_handle_key(COORD_KEY_RIGHT));
    assert(coord_debug_x() == 121 && coord_debug_y() == 80);
    assert(strcmp(coord_debug_last_snippet(), "pos(121, 80)") == 0);

    assert(coord_debug_handle_key(COORD_KEY_DOWN));
    assert(coord_debug_x() == 121 && coord_debug_y() == 81);
    assert(strcmp(coord_debug_last_snippet(), "pos(121, 81)") == 0);

    assert(coord_debug_handle_key(COORD_KEY_LEFT));
    assert(coord_debug_x() == 120 && coord_debug_y() == 81);

    assert(coord_debug_handle_key(COORD_KEY_UP));
    assert(coord_debug_x() == 120 && coord_debug_y() == 80);
    assert(strcmp(coord_debug_last_snippet(), "pos(120, 80)") == 0);

    coord_debug_unlock();
    assert(!coord_debug_is_locked());
    coord_debug_hide_overlay();
    assert(!coord_debug_is_overlay_visible());
    coord_debug_shutdown();
}

static void test_pkg_special_file_types(void) {
    char tmpdir[] = "/tmp/spl_file_types_XXXXXX";
    assert(mkdtemp(tmpdir) != NULL);

    char app_path[512], view_path[512], style_path[512], comp_path[512];
    snprintf(app_path, sizeof(app_path), "%s/app.spl", tmpdir);
    snprintf(view_path, sizeof(view_path), "%s/home.splv", tmpdir);
    snprintf(style_path, sizeof(style_path), "%s/theme.spls", tmpdir);
    snprintf(comp_path, sizeof(comp_path), "%s/card.splc", tmpdir);

    write_file_str(app_path, "spl.main.app\npack.app\ndf run() { return 1 }\n");
    write_file_str(view_path, "splv.home.layout\npack.view\ndf render() { return 2 }\n");
    write_file_str(style_path, "spls.theme.dark\npack.style\ndf tokens() { return 3 }\n");
    write_file_str(comp_path, "splc.card.widget\npack.comp\ndf build() { return 4 }\n");

    SplPkgTable table;
    spl_pkg_table_init(&table);
    int n = spl_pkg_scan_dir(&table, tmpdir);
    assert(n == 4);

    const SplPkgEntry *e_app = spl_pkg_find(&table, "spl.main.app");
    assert(e_app != NULL && e_app->kind == SPL_FILE_APP);

    const SplPkgEntry *e_view = spl_pkg_find(&table, "splv.home.layout");
    assert(e_view != NULL && e_view->kind == SPL_FILE_VIEW && spl_pkg_has_symbol(e_view, "render"));

    const SplPkgEntry *e_style = spl_pkg_find(&table, "spls.theme.dark");
    assert(e_style != NULL && e_style->kind == SPL_FILE_STYLE && spl_pkg_has_symbol(e_style, "tokens"));

    const SplPkgEntry *e_comp = spl_pkg_find(&table, "splc.card.widget");
    assert(e_comp != NULL && e_comp->kind == SPL_FILE_COMPONENT && spl_pkg_has_symbol(e_comp, "build"));

    spl_pkg_table_free(&table);
    unlink(app_path);
    unlink(view_path);
    unlink(style_path);
    unlink(comp_path);
    rmdir(tmpdir);
}

static void test_pkg_strict_file_rules(void) {
    char err[256];
    SplParseResult res;

    SplAstNode *loop_ast = spl_parse("while (true) { x = 1 }", &res);
    assert(loop_ast != NULL && !res.had_error);
    assert(spl_validate_file_rules(SPL_FILE_APP, loop_ast, err, sizeof(err)));
    assert(!spl_validate_file_rules(SPL_FILE_VIEW, loop_ast, err, sizeof(err)));
    spl_ast_free(loop_ast);

    SplAstNode *view_ast = spl_parse("btn = spl.Button(\"Hi\", -> {})", &res);
    assert(view_ast != NULL && !res.had_error);
    assert(spl_validate_file_rules(SPL_FILE_VIEW, view_ast, err, sizeof(err)));
    spl_ast_free(view_ast);

    SplAstNode *style_ok = spl_parse("bg = \"#111\"", &res);
    assert(style_ok != NULL && !res.had_error);
    assert(spl_validate_file_rules(SPL_FILE_STYLE, style_ok, err, sizeof(err)));
    spl_ast_free(style_ok);

    SplAstNode *style_bad = spl_parse("df bad() { return 1 }", &res);
    assert(style_bad != NULL && !res.had_error);
    assert(!spl_validate_file_rules(SPL_FILE_STYLE, style_bad, err, sizeof(err)));
    spl_ast_free(style_bad);

    SplAstNode *comp_ok = spl_parse("df Card() { return 1 }", &res);
    assert(comp_ok != NULL && !res.had_error);
    assert(spl_validate_file_rules(SPL_FILE_COMPONENT, comp_ok, err, sizeof(err)));
    spl_ast_free(comp_ok);

    SplAstNode *comp_bad = spl_parse("win.show()", &res);
    assert(comp_bad != NULL && !res.had_error);
    assert(!spl_validate_file_rules(SPL_FILE_COMPONENT, comp_bad, err, sizeof(err)));
    spl_ast_free(comp_bad);
}

static void test_vm_import_baked_in_lib(void) {
    gui_set_headless(true);
    SplVM *vm = spl_vm_new();
    spl_stdlib_register(vm);
    spl_gui_register(vm);

    SplValue out = spl_val_null();
    int rc = spl_eval_source(vm, "backgrounds.solid(\"#000\")", &out);
    assert(rc != 0 || spl_vm_had_error(vm));
    spl_val_release(out);
    spl_vm_free(vm);

    vm = spl_vm_new();
    spl_stdlib_register(vm);
    spl_gui_register(vm);
    out = spl_val_null();
    rc = spl_eval_source(vm,
        "import spl.backgrounds to pack.age.fun, main.spl\n"
        "{spl.backgrounds {\n"
        "import}\n"
        "import spl.colors to pack.age.fun, main.spl\n"
        "{spl.colors {\n"
        "import}\n"
        "backgrounds.solid(\"#000\")\n"
        "colors.hex(\"#ff00aa\")\n",
        &out);
    assert(rc == 0);
    assert(!spl_vm_had_error(vm));
    spl_val_release(out);
    spl_vm_free(vm);
}

int main(void) {
    printf("Running SPL package & coord-debug unit tests:\n");
    TEST(pkg_three_line_header_and_resolution);
    TEST(vm_cross_file_package_calls_and_spl_alias);
    TEST(coord_debug_headless_picker_and_nudge);
    TEST(pkg_special_file_types);
    TEST(pkg_strict_file_rules);
    TEST(vm_import_baked_in_lib);
    printf("All package & coord-debug unit tests passed!\n");
    return 0;
}
