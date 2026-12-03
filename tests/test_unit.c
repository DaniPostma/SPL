#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ast.h"
#include "gui.h"
#include "lexer.h"
#include "parser.h"
#include "stdlib_spl.h"
#include "vm.h"

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name)                                                             \
    static void test_##name(void);                                             \
    static void run_##name(void) {                                             \
        tests_run++;                                                           \
        printf("  [TEST] %s... ", #name);                                      \
        fflush(stdout);                                                        \
        test_##name();                                                         \
        tests_passed++;                                                        \
        printf("PASS\n");                                                      \
    }                                                                          \
    static void test_##name(void)

TEST(lexer_comments_and_shebang) {
    const char *src =
        "#!/usr/bin/env spl\n"
        "# single line comment\n"
        "##( inline comment )##\n"
        "##(\n"
        "  multi-line\n"
        "  ##( nested comment )##\n"
        ")##\n"
        "x = 42\n";
    SplLexer lex;
    spl_lexer_init(&lex, src, strlen(src));

    SplToken t;
    do {
        t = spl_lexer_next(&lex);
    } while (t.type == TOK_NEWLINE);

    assert(t.type == TOK_IDENT);
    assert(t.length == 1 && strncmp(t.start, "x", 1) == 0);

    t = spl_lexer_next(&lex);
    assert(t.type == TOK_EQ);

    t = spl_lexer_next(&lex);
    assert(t.type == TOK_INT);
    assert(t.length == 2 && strncmp(t.start, "42", 2) == 0);

    do {
        t = spl_lexer_next(&lex);
    } while (t.type == TOK_NEWLINE);
    assert(t.type == TOK_EOF);
}

TEST(lexer_df_and_tokens) {
    const char *src = "df.Window(\"Hi\", 800, 600) -> { return true }\n";
    SplLexer lex;
    spl_lexer_init(&lex, src, strlen(src));

    assert(spl_lexer_next(&lex).type == TOK_DF);
    assert(spl_lexer_next(&lex).type == TOK_DOT);
    SplToken win = spl_lexer_next(&lex);
    assert(win.type == TOK_IDENT);
    assert(win.length == 6 && strncmp(win.start, "Window", 6) == 0);
    assert(spl_lexer_next(&lex).type == TOK_LPAREN);
    assert(spl_lexer_next(&lex).type == TOK_STRING);
    assert(spl_lexer_next(&lex).type == TOK_COMMA);
    assert(spl_lexer_next(&lex).type == TOK_INT);
    assert(spl_lexer_next(&lex).type == TOK_COMMA);
    assert(spl_lexer_next(&lex).type == TOK_INT);
    assert(spl_lexer_next(&lex).type == TOK_RPAREN);
    assert(spl_lexer_next(&lex).type == TOK_ARROW);
    assert(spl_lexer_next(&lex).type == TOK_LBRACE);
    assert(spl_lexer_next(&lex).type == TOK_RETURN);
    assert(spl_lexer_next(&lex).type == TOK_TRUE);
    assert(spl_lexer_next(&lex).type == TOK_RBRACE);
}

TEST(parser_ast_and_functions) {
    const char *src =
        "##( function + gui call )##\n"
        "df add(a, b) {\n"
        "    return a + b\n"
        "}\n"
        "win = df.Window(\"Test\", 320, 240)\n";
    SplParseResult res;
    SplAstNode *ast = spl_parse(src, &res);
    assert(ast != NULL);
    assert(!res.had_error);
    assert(ast->kind == AST_PROGRAM);
    spl_ast_free(ast);
}

TEST(vm_eval_and_stdlib) {
    SplVM *vm = spl_vm_new();
    assert(vm != NULL);
    spl_stdlib_register(vm);

    const char *src =
        "##( test arithmetic, df, stdlib )##\n"
        "df square(n) { return n * n }\n"
        "a = square(5)\n"
        "b = math.sqrt(16)\n"
        "s = str.upper(\"spl\")\n"
        "xs = [1, 2, 3]\n"
        "list.push(xs, 4)\n"
        "a + b\n";
    SplValue out = spl_val_null();
    int rc = spl_eval_source(vm, src, &out);
    if (rc != 0) fprintf(stderr, "VM error: %s\n", spl_vm_error(vm));
    assert(rc == 0);
    assert(!spl_vm_had_error(vm));
    assert(out.type == VAL_FLOAT || out.type == VAL_INT);
    double val = (out.type == VAL_FLOAT) ? out.as.float_val : (double)out.as.int_val;
    assert(fabs(val - 29.0) < 1e-6);
    spl_val_release(out);

    bool found = false;
    SplValue s_val = spl_vm_get_global(vm, "s", &found);
    assert(found && s_val.type == VAL_STRING);
    assert(strcmp(s_val.as.str_val->data, "SPL") == 0);
    spl_val_release(s_val);

    spl_vm_free(vm);
}

TEST(gui_headless_window_and_button) {
    gui_set_headless(true);
    SplVM *vm = spl_vm_new();
    spl_stdlib_register(vm);
    spl_gui_register(vm);

    const char *src =
        "clicked = 0\n"
        "win = df.Window(\"My App\", 400, 300)\n"
        "btn = df.Button(\"Press\", -> {\n"
        "    clicked = clicked + 1\n"
        "    df.Alert(\"clicked!\")\n"
        "})\n"
        "win.add(btn)\n"
        "win.theme(\"dark\")\n"
        "win.show()\n";
    SplValue out = spl_val_null();
    int rc = spl_eval_source(vm, src, &out);
    if (rc != 0) fprintf(stderr, "VM error: %s\n", spl_vm_error(vm));
    assert(rc == 0);
    spl_val_release(out);

    bool found = false;
    SplValue btn = spl_vm_get_global(vm, "btn", &found);
    assert(found);
    int btn_id = 0;
    if (btn.type == VAL_INT) {
        btn_id = (int)btn.as.int_val;
    } else if (btn.type == VAL_PTR) {
        btn_id = (int)(intptr_t)btn.as.ptr_val;
    } else if (btn.type == VAL_MAP) {
        bool ok_id = false;
        SplValue idv = spl_map_get(btn, "_id", &ok_id);
        if (!ok_id) idv = spl_map_get(btn, "id", &ok_id);
        assert(ok_id && idv.type == VAL_INT);
        btn_id = (int)idv.as.int_val;
        spl_val_release(idv);
    } else {
        assert(0 && "unexpected widget value type");
    }
    gui_headless_simulate_click(btn_id);
    spl_val_release(btn);

    SplValue clicked = spl_vm_get_global(vm, "clicked", &found);
    assert(found && clicked.type == VAL_INT);
    assert(clicked.as.int_val == 1);
    spl_val_release(clicked);

    const char *alert = gui_headless_last_alert();
    assert(alert != NULL && strcmp(alert, "clicked!") == 0);

    spl_vm_free(vm);
}

int main(void) {
    printf("Running SPL C unit tests:\n");
    run_lexer_comments_and_shebang();
    run_lexer_df_and_tokens();
    run_parser_ast_and_functions();
    run_vm_eval_and_stdlib();
    run_gui_headless_window_and_button();
    printf("Unit tests: %d/%d passed.\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
