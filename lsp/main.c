#define _POSIX_C_SOURCE 200809L
#include "lsp.h"
#include "parser.h"
#include "pkg.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---------- Dynamic string buffer ---------- */

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} StrBuf;

static void sb_init(StrBuf *sb) {
    sb->cap = 256;
    sb->len = 0;
    sb->data = malloc(sb->cap);
    if (sb->data) sb->data[0] = '\0';
}

static void sb_append_n(StrBuf *sb, const char *s, size_t n) {
    if (!sb->data) return;
    if (sb->len + n + 1 >= sb->cap) {
        while (sb->len + n + 1 >= sb->cap) sb->cap *= 2;
        char *nd = realloc(sb->data, sb->cap);
        if (!nd) return;
        sb->data = nd;
    }
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

static void sb_append(StrBuf *sb, const char *s) {
    sb_append_n(sb, s, strlen(s));
}

static void sb_free(StrBuf *sb) {
    free(sb->data);
    sb->data = NULL;
    sb->len = sb->cap = 0;
}

/* ---------- LSP Transport ---------- */

static void send_message(const char *json_body) {
    size_t len = strlen(json_body);
    fprintf(stdout, "Content-Length: %zu\r\n\r\n%s", len, json_body);
    fflush(stdout);
}

static void send_response_raw(const JsonValue *id, const char *result_json) {
    StrBuf sb;
    sb_init(&sb);
    sb_append(&sb, "{\"jsonrpc\":\"2.0\",\"id\":");
    if (!id || id->type == JSON_NULL) {
        sb_append(&sb, "null");
    } else if (id->type == JSON_NUMBER) {
        char num[64];
        snprintf(num, sizeof(num), "%.0f", id->u.number);
        sb_append(&sb, num);
    } else if (id->type == JSON_STRING) {
        char *esc = json_escape(id->u.string);
        sb_append(&sb, "\"");
        sb_append(&sb, esc ? esc : "");
        sb_append(&sb, "\"");
        free(esc);
    } else {
        sb_append(&sb, "null");
    }
    sb_append(&sb, ",\"result\":");
    sb_append(&sb, result_json ? result_json : "null");
    sb_append(&sb, "}");
    send_message(sb.data);
    sb_free(&sb);
}

static void send_notification(const char *method, const char *params_json) {
    StrBuf sb;
    sb_init(&sb);
    sb_append(&sb, "{\"jsonrpc\":\"2.0\",\"method\":\"");
    sb_append(&sb, method);
    sb_append(&sb, "\",\"params\":");
    sb_append(&sb, params_json ? params_json : "{}");
    sb_append(&sb, "}");
    send_message(sb.data);
    sb_free(&sb);
}

static char *read_message(void) {
    char line[512];
    size_t content_length = 0;
    int got_header = 0;

    while (fgets(line, sizeof(line), stdin)) {
        if (strcmp(line, "\r\n") == 0 || strcmp(line, "\n") == 0) {
            if (got_header) break;
            continue;
        }
        got_header = 1;
        if (strncasecmp(line, "Content-Length:", 15) == 0) {
            content_length = (size_t)strtoul(line + 15, NULL, 10);
        }
    }

    if (!got_header || content_length == 0) return NULL;

    char *buf = malloc(content_length + 1);
    if (!buf) return NULL;

    size_t total = 0;
    while (total < content_length) {
        size_t n = fread(buf + total, 1, content_length - total, stdin);
        if (n == 0) {
            free(buf);
            return NULL;
        }
        total += n;
    }
    buf[content_length] = '\0';
    return buf;
}

/* ---------- Document Store ---------- */

typedef struct {
    char *uri;
    char *text;
    size_t len;
} Document;

static Document *g_docs = NULL;
static size_t g_doc_count = 0;
static size_t g_doc_cap = 0;

static Document *find_doc(const char *uri) {
    if (!uri) return NULL;
    for (size_t i = 0; i < g_doc_count; i++) {
        if (strcmp(g_docs[i].uri, uri) == 0) return &g_docs[i];
    }
    return NULL;
}

static void set_doc(const char *uri, const char *text) {
    if (!uri || !text) return;
    Document *d = find_doc(uri);
    if (d) {
        free(d->text);
        d->len = strlen(text);
        d->text = strdup(text);
        return;
    }
    if (g_doc_count == g_doc_cap) {
        g_doc_cap = g_doc_cap ? g_doc_cap * 2 : 16;
        Document *nd = realloc(g_docs, g_doc_cap * sizeof(Document));
        if (!nd) return;
        g_docs = nd;
    }
    g_docs[g_doc_count].uri = strdup(uri);
    g_docs[g_doc_count].text = strdup(text);
    g_docs[g_doc_count].len = strlen(text);
    g_doc_count++;
}

static void remove_doc(const char *uri) {
    if (!uri) return;
    for (size_t i = 0; i < g_doc_count; i++) {
        if (strcmp(g_docs[i].uri, uri) == 0) {
            free(g_docs[i].uri);
            free(g_docs[i].text);
            g_docs[i] = g_docs[g_doc_count - 1];
            g_doc_count--;
            return;
        }
    }
}

/* ---------- Language Metadata ---------- */

typedef struct {
    const char *label;
    const char *insert_text;
    int kind; /* 2=Method, 3=Function, 14=Keyword, 9=Module */
    const char *detail;
    const char *doc;
} SymbolInfo;

static const SymbolInfo DF_SYMBOLS[] = {
    {"df.Window()", "df.Window()", 3, "df.Window(title, width, height)", "Create a desktop GUI window."},
    {"df.Button()", "df.Button()", 3, "df.Button(label, on_click)", "Create a clickable button widget."},
    {"df.Label()",  "df.Label()",  3, "df.Label(text)", "Create a text label widget."},
    {"df.Input()",  "df.Input()",  3, "df.Input(placeholder, on_change)", "Create a text input field."},
    {"df.Row()",    "df.Row()",    3, "df.Row(children...)", "Arrange child widgets horizontally."},
    {"df.Col()",    "df.Col()",    3, "df.Col(children...)", "Arrange child widgets vertically."},
};

static const SymbolInfo DF_MEMBERS[] = {
    {"Window", "Window()", 2, "df.Window(title, width, height)", "Create a desktop GUI window."},
    {"Button", "Button()", 2, "df.Button(label, on_click)", "Create a clickable button widget."},
    {"Label",  "Label()",  2, "df.Label(text)", "Create a text label widget."},
    {"Input",  "Input()",  2, "df.Input(placeholder, on_change)", "Create a text input field."},
    {"Box",    "Box()",    2, "df.Box(children...)", "Create a container box widget."},
    {"Row",    "Row()",    2, "df.Row(children...)", "Arrange child widgets horizontally."},
    {"Col",    "Col()",    2, "df.Col(children...)", "Arrange child widgets vertically."},
    {"Slider", "Slider()", 2, "df.Slider(min, max, value, on_change)", "Create a slider widget."},
    {"Check",  "Check()",  2, "df.Check(label, checked, on_change)", "Create a checkbox widget."},
    {"Canvas", "Canvas()", 2, "df.Canvas(width, height, on_draw)", "Create a custom drawing canvas."},
    {"Alert",  "Alert()",  2, "df.Alert(message)", "Show a modal alert dialog."},
};

static const SymbolInfo MATH_MEMBERS[] = {
    {"sin", "sin()", 2, "math.sin(x)", "Sine of x (radians)."},
    {"cos", "cos()", 2, "math.cos(x)", "Cosine of x (radians)."},
    {"tan", "tan()", 2, "math.tan(x)", "Tangent of x (radians)."},
    {"asin", "asin()", 2, "math.asin(x)", "Arcsine of x."},
    {"acos", "acos()", 2, "math.acos(x)", "Arccosine of x."},
    {"atan", "atan()", 2, "math.atan(x)", "Arctangent of x."},
    {"atan2", "atan2()", 2, "math.atan2(y, x)", "Arctangent of y/x."},
    {"sqrt", "sqrt()", 2, "math.sqrt(x)", "Square root of x."},
    {"pow", "pow()", 2, "math.pow(x, y)", "x raised to the power y."},
    {"exp", "exp()", 2, "math.exp(x)", "e^x."},
    {"log", "log()", 2, "math.log(x)", "Natural logarithm of x."},
    {"log10", "log10()", 2, "math.log10(x)", "Base-10 logarithm of x."},
    {"abs", "abs()", 2, "math.abs(x)", "Absolute value of x."},
    {"floor", "floor()", 2, "math.floor(x)", "Largest integer <= x."},
    {"ceil", "ceil()", 2, "math.ceil(x)", "Smallest integer >= x."},
    {"round", "round()", 2, "math.round(x)", "Round x to nearest integer."},
    {"min", "min()", 2, "math.min(a, b)", "Smaller of a and b."},
    {"max", "max()", 2, "math.max(a, b)", "Larger of a and b."},
    {"clamp", "clamp()", 2, "math.clamp(x, lo, hi)", "Clamp x between lo and hi."},
    {"rand", "rand()", 2, "math.rand()", "Random float in [0, 1)."},
    {"randint", "randint()", 2, "math.randint(lo, hi)", "Random integer in [lo, hi]."},
    {"seed", "seed()", 2, "math.seed(s)", "Seed the random number generator."},
    {"PI", "PI", 21, "math.PI", "Pi constant (~3.14159)."},
    {"E", "E", 21, "math.E", "Euler's number (~2.71828)."},
};

static const SymbolInfo STR_MEMBERS[] = {
    {"len", "len()", 2, "str.len(s)", "Length of string s."},
    {"upper", "upper()", 2, "str.upper(s)", "Uppercase copy of s."},
    {"lower", "lower()", 2, "str.lower(s)", "Lowercase copy of s."},
    {"trim", "trim()", 2, "str.trim(s)", "Trim leading/trailing whitespace."},
    {"split", "split()", 2, "str.split(s, sep)", "Split s by separator."},
    {"join", "join()", 2, "str.join(list, sep)", "Join list elements with separator."},
    {"contains", "contains()", 2, "str.contains(s, sub)", "True if s contains sub."},
    {"starts_with", "starts_with()", 2, "str.starts_with(s, prefix)", "True if s starts with prefix."},
    {"ends_with", "ends_with()", 2, "str.ends_with(s, suffix)", "True if s ends with suffix."},
    {"replace", "replace()", 2, "str.replace(s, old, new)", "Replace occurrences of old with new."},
    {"substr", "substr()", 2, "str.substr(s, start, len)", "Substring of s."},
};

static const SymbolInfo LIST_MEMBERS[] = {
    {"len", "len()", 2, "list.len(xs)", "Length of list xs."},
    {"push", "push()", 2, "list.push(xs, val)", "Append val to xs."},
    {"pop", "pop()", 2, "list.pop(xs)", "Remove and return last element."},
    {"map", "map()", 2, "list.map(xs, fn)", "Transform each element with fn."},
    {"filter", "filter()", 2, "list.filter(xs, fn)", "Keep elements where fn returns true."},
    {"reverse", "reverse()", 2, "list.reverse(xs)", "Reverse list in place or copy."},
    {"contains", "contains()", 2, "list.contains(xs, val)", "True if xs contains val."},
};

static const SymbolInfo FS_MEMBERS[] = {
    {"exists", "exists()", 2, "fs.exists(path)", "True if path exists."},
    {"read", "read()", 2, "fs.read(path)", "Read file contents as string."},
    {"write", "write()", 2, "fs.write(path, content)", "Write string to file."},
    {"append", "append()", 2, "fs.append(path, content)", "Append string to file."},
    {"remove", "remove()", 2, "fs.remove(path)", "Delete file at path."},
};

static const SymbolInfo TIME_MEMBERS[] = {
    {"now", "now()", 2, "time.now()", "Current Unix timestamp (seconds)."},
    {"now_ms", "now_ms()", 2, "time.now_ms()", "Current timestamp in milliseconds."},
    {"sleep", "sleep()", 2, "time.sleep(ms)", "Sleep for ms milliseconds."},
    {"format", "format()", 2, "time.format(ts, fmt)", "Format timestamp."},
};

static const SymbolInfo SYS_MEMBERS[] = {
    {"args", "args()", 2, "sys.args()", "Command-line arguments list."},
    {"env", "env()", 2, "sys.env(name)", "Get environment variable."},
    {"exit", "exit()", 2, "sys.exit(code)", "Exit process with status code."},
};

static const SymbolInfo STDLIB_SYMBOLS[] = {
    {"print",      "print()",      3, "print(value...)", "Print values to stdout."},
    {"println",    "println()",    3, "println(value...)", "Print values to stdout with a newline."},
    {"len",        "len()",        3, "len(collection)", "Return the length of a string, array, or map."},
    {"str",        "str()",        3, "str(value)", "Convert a value to a string."},
    {"int",        "int()",        3, "int(value)", "Convert a value to an integer."},
    {"float",      "float()",      3, "float(value)", "Convert a value to a floating-point number."},
    {"type",       "type()",       3, "type(value)", "Return the runtime type name of a value."},
    {"range",      "range()",      3, "range(start, end)", "Generate a range of integers."},
    {"append",     "append()",     3, "append(array, item)", "Append an item to an array."},
    {"keys",       "keys()",       3, "keys(map)", "Return an array of keys in a map."},
    {"values",     "values()",     3, "values(map)", "Return an array of values in a map."},
    {"abs",        "abs()",        3, "abs(x)", "Return the absolute value of x."},
    {"min",        "min()",        3, "min(a, b)", "Return the smaller of two numbers."},
    {"max",        "max()",        3, "max(a, b)", "Return the larger of two numbers."},
    {"sqrt",       "sqrt()",       3, "sqrt(x)", "Return the square root of x."},
    {"read_file",  "read_file()",  3, "read_file(path)", "Read a file's contents as a string."},
    {"write_file", "write_file()", 3, "write_file(path, content)", "Write a string to a file."},
    {"exit",       "exit()",       3, "exit(code)", "Terminate the program with an exit code."},
};

static const char *KEYWORDS[] = {
    "fn", "let", "mut", "if", "else", "while", "for", "in",
    "return", "break", "continue", "struct", "enum", "match",
    "import", "export", "true", "false", "null", "and", "or", "not"
};

/* ---------- Diagnostics ---------- */

typedef struct {
    char ch;
    int line;
    int col;
} Bracket;

static void append_diag(StrBuf *diags, int *count, int line, int col, int end_col, const char *msg) {
    if (*count > 0) sb_append(diags, ",");
    char *esc = json_escape(msg);
    char buf[512];
    snprintf(buf, sizeof(buf),
             "{\"range\":{\"start\":{\"line\":%d,\"character\":%d},"
             "\"end\":{\"line\":%d,\"character\":%d}},"
             "\"severity\":1,\"source\":\"spl-lsp\",\"message\":\"%s\"}",
             line, col, line, end_col > col ? end_col : col + 1, esc ? esc : msg);
    free(esc);
    sb_append(diags, buf);
    (*count)++;
}

static SplFileKind file_kind_from_uri(const char *uri) {
    if (!uri) return SPL_FILE_APP;
    size_t n = strlen(uri);
    if (n >= 5 && strcmp(uri + n - 5, ".splv") == 0) return SPL_FILE_VIEW;
    if (n >= 5 && strcmp(uri + n - 5, ".spls") == 0) return SPL_FILE_STYLE;
    if (n >= 5 && strcmp(uri + n - 5, ".splc") == 0) return SPL_FILE_COMPONENT;
    return SPL_FILE_APP;
}

static void publish_diagnostics(const char *uri, const char *text) {
    StrBuf diags;
    sb_init(&diags);
    sb_append(&diags, "[");
    int diag_count = 0;

    if (text && text[0] != '\0') {
        SplParseResult res;
        memset(&res, 0, sizeof(res));
        SplAstNode *ast = spl_parse_with_file(text, uri ? uri : "<spl>", &res);
        if (!ast || res.had_error) {
            int line = res.error_line > 0 ? res.error_line - 1 : 0;
            int col = res.error_col > 0 ? res.error_col - 1 : 0;
            const char *msg = res.error_msg[0] ? res.error_msg : "Syntax error";
            append_diag(&diags, &diag_count, line, col, col + 1, msg);
        } else {
            char rule_err[512] = "";
            if (!spl_validate_file_rules(file_kind_from_uri(uri), ast, rule_err, sizeof(rule_err))) {
                append_diag(&diags, &diag_count, 0, 0, 1, rule_err[0] ? rule_err : "File rule validation failed");
            }
        }
        if (ast) spl_ast_free(ast);
    }

    sb_append(&diags, "]");

    char *esc_uri = json_escape(uri);
    StrBuf params;
    sb_init(&params);
    sb_append(&params, "{\"uri\":\"");
    sb_append(&params, esc_uri ? esc_uri : "");
    sb_append(&params, "\",\"diagnostics\":");
    sb_append(&params, diags.data);
    sb_append(&params, "}");
    free(esc_uri);

    send_notification("textDocument/publishDiagnostics", params.data);
    sb_free(&params);
    sb_free(&diags);
}

/* ---------- Cursor & Completion / Hover ---------- */

static size_t pos_to_offset(const char *text, int target_line, int target_char) {
    if (!text) return 0;
    int line = 0;
    int col = 0;
    size_t i = 0;
    while (text[i]) {
        if (line == target_line && col == target_char) return i;
        if (text[i] == '\n') {
            if (line == target_line) return i;
            line++;
            col = 0;
        } else {
            col++;
        }
        i++;
    }
    return i;
}

static void append_completion_item(StrBuf *sb, int *first, const char *label,
                                   const char *insert_text, int kind,
                                   const char *detail, const char *doc) {
    if (!*first) sb_append(sb, ",");
    *first = 0;
    char *e_label = json_escape(label);
    char *e_ins = json_escape(insert_text);
    char *e_det = json_escape(detail);
    char *e_doc = json_escape(doc);

    sb_append(sb, "{\"label\":\"");
    sb_append(sb, e_label);
    sb_append(sb, "\",\"kind\":");
    char kbuf[16];
    snprintf(kbuf, sizeof(kbuf), "%d", kind);
    sb_append(sb, kbuf);
    if (insert_text) {
        sb_append(sb, ",\"insertText\":\"");
        sb_append(sb, e_ins);
        sb_append(sb, "\"");
        if (strchr(insert_text, '$') != NULL) {
            sb_append(sb, ",\"insertTextFormat\":2");
        }
    }
    if (detail) {
        sb_append(sb, ",\"detail\":\"");
        sb_append(sb, e_det);
        sb_append(sb, "\"");
    }
    if (doc) {
        sb_append(sb, ",\"documentation\":\"");
        sb_append(sb, e_doc);
        sb_append(sb, "\"");
    }
    sb_append(sb, "}");

    free(e_label);
    free(e_ins);
    free(e_det);
    free(e_doc);
}

static void append_symbol_list(StrBuf *sb, int *first, const SymbolInfo *syms, size_t count) {
    for (size_t i = 0; i < count; i++) {
        append_completion_item(sb, first, syms[i].label,
                               syms[i].insert_text, syms[i].kind,
                               syms[i].detail, syms[i].doc);
    }
}

typedef struct {
    StrBuf *sb;
    int *first;
} PkgEmitCtx;

static void pkg_emit_adapter(void *ctx, const char *label, const char *insert_text,
                             int kind, const char *detail, const char *doc) {
    PkgEmitCtx *p = (PkgEmitCtx *)ctx;
    append_completion_item(p->sb, p->first, label, insert_text, kind, detail, doc);
}

static int has_module_prefix(const char *text, size_t start, const char *mod) {
    size_t mlen = strlen(mod);
    if (start < mlen + 1) return 0;
    if (text[start - 1] != '.') return 0;
    if (strncmp(text + start - 1 - mlen, mod, mlen) != 0) return 0;
    if (start - 1 - mlen > 0) {
        char prev = text[start - 2 - mlen];
        if (isalnum((unsigned char)prev) || prev == '_') return 0;
    }
    return 1;
}

static void handle_completion(const JsonValue *id, const JsonValue *params) {
    const JsonValue *td = json_get(params, "textDocument");
    const JsonValue *pos = json_get(params, "position");
    const char *uri = json_str(json_get(td, "uri"));
    int line = (int)json_num(json_get(pos, "line"), 0);
    int ch = (int)json_num(json_get(pos, "character"), 0);

    Document *doc = find_doc(uri);
    const SymbolInfo *mod_syms = NULL;
    size_t mod_count = 0;

    if (doc && doc->text) {
        size_t off = pos_to_offset(doc->text, line, ch);
        size_t start = off;
        while (start > 0 && (isalnum((unsigned char)doc->text[start - 1]) || doc->text[start - 1] == '_')) {
            start--;
        }
        if (has_module_prefix(doc->text, start, "df")) {
            mod_syms = DF_MEMBERS; mod_count = sizeof(DF_MEMBERS) / sizeof(DF_MEMBERS[0]);
        } else if (has_module_prefix(doc->text, start, "math")) {
            mod_syms = MATH_MEMBERS; mod_count = sizeof(MATH_MEMBERS) / sizeof(MATH_MEMBERS[0]);
        } else if (has_module_prefix(doc->text, start, "str")) {
            mod_syms = STR_MEMBERS; mod_count = sizeof(STR_MEMBERS) / sizeof(STR_MEMBERS[0]);
        } else if (has_module_prefix(doc->text, start, "list")) {
            mod_syms = LIST_MEMBERS; mod_count = sizeof(LIST_MEMBERS) / sizeof(LIST_MEMBERS[0]);
        } else if (has_module_prefix(doc->text, start, "fs")) {
            mod_syms = FS_MEMBERS; mod_count = sizeof(FS_MEMBERS) / sizeof(FS_MEMBERS[0]);
        } else if (has_module_prefix(doc->text, start, "time")) {
            mod_syms = TIME_MEMBERS; mod_count = sizeof(TIME_MEMBERS) / sizeof(TIME_MEMBERS[0]);
        } else if (has_module_prefix(doc->text, start, "sys")) {
            mod_syms = SYS_MEMBERS; mod_count = sizeof(SYS_MEMBERS) / sizeof(SYS_MEMBERS[0]);
        }
    }

    StrBuf sb;
    sb_init(&sb);
    sb_append(&sb, "{\"isIncomplete\":false,\"items\":[");
    int first = 1;

    if (mod_syms) {
        append_symbol_list(&sb, &first, mod_syms, mod_count);
    } else if (doc && doc->text) {
        size_t off = pos_to_offset(doc->text, line, ch);
        if (off >= 8 && strncmp(doc->text + off - 8, "package=", 8) == 0) {
            append_completion_item(&sb, &first, "package=(\"pack.age.app\")",
                                   "\"${1:pack.age.app}\")", 15,
                                   "SPL package header", "Declare this file's SPL package name.");
        } else {
            PkgEmitCtx pctx = { &sb, &first };
            if (!pkg_complete(doc->text, off, pkg_emit_adapter, &pctx)) {
                append_completion_item(&sb, &first, "df.", "df.", 9, "Dwarf/SPL UI module", "UI widget namespace (Window, Button, Label, Input, Box, Row, Col, Slider, Check, Canvas, Alert).");
                append_completion_item(&sb, &first, "math", "math.", 9, "math module", "Math functions and constants (sin, cos, sqrt, PI, E, ...).");
                append_completion_item(&sb, &first, "str", "str.", 9, "str module", "String manipulation functions.");
                append_completion_item(&sb, &first, "list", "list.", 9, "list module", "List manipulation functions.");
                append_completion_item(&sb, &first, "fs", "fs.", 9, "fs module", "Filesystem functions.");
                append_completion_item(&sb, &first, "time", "time.", 9, "time module", "Time and sleep functions.");
                append_completion_item(&sb, &first, "sys", "sys.", 9, "sys module", "System args, env, and exit.");
                append_symbol_list(&sb, &first, DF_SYMBOLS, sizeof(DF_SYMBOLS) / sizeof(DF_SYMBOLS[0]));
                append_symbol_list(&sb, &first, STDLIB_SYMBOLS, sizeof(STDLIB_SYMBOLS) / sizeof(STDLIB_SYMBOLS[0]));
                for (size_t i = 0; i < sizeof(KEYWORDS) / sizeof(KEYWORDS[0]); i++) {
                    append_completion_item(&sb, &first, KEYWORDS[i], KEYWORDS[i], 14, "keyword", NULL);
                }
            }
        }
    } else {
        PkgEmitCtx pctx = { &sb, &first };
        pkg_complete(NULL, 0, pkg_emit_adapter, &pctx);
    }

    sb_append(&sb, "]}");
    send_response_raw(id, sb.data);
    sb_free(&sb);
}

static void handle_hover(const JsonValue *id, const JsonValue *params) {
    const JsonValue *td = json_get(params, "textDocument");
    const JsonValue *pos = json_get(params, "position");
    const char *uri = json_str(json_get(td, "uri"));
    int line = (int)json_num(json_get(pos, "line"), 0);
    int ch = (int)json_num(json_get(pos, "character"), 0);

    Document *doc = find_doc(uri);
    if (!doc || !doc->text) {
        send_response_raw(id, "null");
        return;
    }

    size_t off = pos_to_offset(doc->text, line, ch);
    size_t start = off;
    size_t end = off;
    while (start > 0 && (isalnum((unsigned char)doc->text[start - 1]) || doc->text[start - 1] == '_' || doc->text[start - 1] == '.')) {
        start--;
    }
    while (end < doc->len && (isalnum((unsigned char)doc->text[end]) || doc->text[end] == '_')) {
        end++;
    }

    if (end <= start || end - start >= 128) {
        send_response_raw(id, "null");
        return;
    }

    char word[128];
    memcpy(word, doc->text + start, end - start);
    word[end - start] = '\0';

    const char *detail = NULL;
    const char *doc_str = NULL;

    for (size_t i = 0; i < sizeof(DF_MEMBERS) / sizeof(DF_MEMBERS[0]); i++) {
        char qualified[64];
        snprintf(qualified, sizeof(qualified), "df.%s", DF_MEMBERS[i].label);
        if (strcmp(word, qualified) == 0) {
            detail = DF_MEMBERS[i].detail;
            doc_str = DF_MEMBERS[i].doc;
            break;
        }
    }

    if (!detail) {
        for (size_t i = 0; i < sizeof(STDLIB_SYMBOLS) / sizeof(STDLIB_SYMBOLS[0]); i++) {
            if (strcmp(word, STDLIB_SYMBOLS[i].label) == 0) {
                detail = STDLIB_SYMBOLS[i].detail;
                doc_str = STDLIB_SYMBOLS[i].doc;
                break;
            }
        }
    }

    if (!detail) {
        for (size_t i = 0; i < sizeof(KEYWORDS) / sizeof(KEYWORDS[0]); i++) {
            if (strcmp(word, KEYWORDS[i]) == 0) {
                detail = word;
                doc_str = "SPL language keyword.";
                break;
            }
        }
    }

    if (!detail) {
        pkg_hover(doc->text, word, &detail, &doc_str);
    }

    if (!detail) {
        send_response_raw(id, "null");
        return;
    }

    StrBuf md;
    sb_init(&md);
    sb_append(&md, "```spl\n");
    sb_append(&md, detail);
    sb_append(&md, "\n```");
    if (doc_str) {
        sb_append(&md, "\n\n");
        sb_append(&md, doc_str);
    }

    char *esc = json_escape(md.data);
    StrBuf res;
    sb_init(&res);
    sb_append(&res, "{\"contents\":{\"kind\":\"markdown\",\"value\":\"");
    sb_append(&res, esc ? esc : "");
    sb_append(&res, "\"}}");
    send_response_raw(id, res.data);

    free(esc);
    sb_free(&res);
    sb_free(&md);
}

static void handle_document_symbol(const JsonValue *id, const JsonValue *params) {
    const JsonValue *td = json_get(params, "textDocument");
    const char *uri = json_str(json_get(td, "uri"));
    Document *doc = find_doc(uri);
    if (!doc || !doc->text) {
        send_response_raw(id, "[]");
        return;
    }

    StrBuf sb;
    sb_init(&sb);
    sb_append(&sb, "[");
    int first = 1;

    const char *p = doc->text;
    int line = 0;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t llen = eol ? (size_t)(eol - p) : strlen(p);
        const char *q = p;
        while ((size_t)(q - p) < llen && (*q == ' ' || *q == '\t')) q++;
        if (llen - (size_t)(q - p) >= 3 && strncmp(q, "df", 2) == 0 && (q[2] == ' ' || q[2] == '\t')) {
            const char *ns = q + 2;
            while ((size_t)(ns - p) < llen && (*ns == ' ' || *ns == '\t')) ns++;
            const char *ne = ns;
            while ((size_t)(ne - p) < llen && (isalnum((unsigned char)*ne) || *ne == '_')) ne++;
            if (ne > ns && (size_t)(ne - ns) < 128) {
                char name[128];
                memcpy(name, ns, (size_t)(ne - ns));
                name[ne - ns] = '\0';
                char *esc = json_escape(name);
                int col = (int)(ns - p);
                int end_col = (int)(ne - p);
                char item[512];
                snprintf(item, sizeof(item),
                         "%s{\"name\":\"%s\",\"kind\":12,"
                         "\"range\":{\"start\":{\"line\":%d,\"character\":%d},\"end\":{\"line\":%d,\"character\":%d}},"
                         "\"selectionRange\":{\"start\":{\"line\":%d,\"character\":%d},\"end\":{\"line\":%d,\"character\":%d}}}",
                         first ? "" : ",", esc ? esc : name,
                         line, col, line, end_col,
                         line, col, line, end_col);
                free(esc);
                sb_append(&sb, item);
                first = 0;
            }
        }
        if (!eol) break;
        p = eol + 1;
        line++;
    }

    sb_append(&sb, "]");
    send_response_raw(id, sb.data);
    sb_free(&sb);
}

/* ---------- Main Loop ---------- */

int main(void) {
    int shutdown_requested = 0;

    while (1) {
        char *raw = read_message();
        if (!raw) break;

        JsonValue *msg = json_parse(raw);
        free(raw);
        if (!msg) continue;

        const char *method = json_str(json_get(msg, "method"));
        const JsonValue *id = json_get(msg, "id");
        const JsonValue *params = json_get(msg, "params");

        if (!method) {
            json_free(msg);
            continue;
        }

        if (strcmp(method, "initialize") == 0) {
            send_response_raw(id,
                "{\"capabilities\":{"
                "\"textDocumentSync\":1,"
                "\"completionProvider\":{\"triggerCharacters\":[\".\",\"=\",\"(\"],\"resolveProvider\":false},"
                "\"hoverProvider\":true,"
                "\"documentSymbolProvider\":true"
                "},\"serverInfo\":{\"name\":\"spl-lsp\",\"version\":\"0.1.0\"}}");
        } else if (strcmp(method, "initialized") == 0) {
            /* no-op */
        } else if (strcmp(method, "shutdown") == 0) {
            shutdown_requested = 1;
            send_response_raw(id, "null");
        } else if (strcmp(method, "exit") == 0) {
            json_free(msg);
            return shutdown_requested ? 0 : 1;
        } else if (strcmp(method, "textDocument/didOpen") == 0) {
            const JsonValue *td = json_get(params, "textDocument");
            const char *uri = json_str(json_get(td, "uri"));
            const char *text = json_str(json_get(td, "text"));
            if (uri && text) {
                set_doc(uri, text);
                publish_diagnostics(uri, text);
            }
        } else if (strcmp(method, "textDocument/didChange") == 0) {
            const JsonValue *td = json_get(params, "textDocument");
            const char *uri = json_str(json_get(td, "uri"));
            const JsonValue *changes = json_get(params, "contentChanges");
            if (uri && changes && changes->type == JSON_ARRAY && changes->u.array.count > 0) {
                const char *text = json_str(json_get(changes->u.array.items[0], "text"));
                if (text) {
                    set_doc(uri, text);
                    publish_diagnostics(uri, text);
                }
            }
        } else if (strcmp(method, "textDocument/didClose") == 0) {
            const JsonValue *td = json_get(params, "textDocument");
            const char *uri = json_str(json_get(td, "uri"));
            if (uri) {
                remove_doc(uri);
                publish_diagnostics(uri, "");
            }
        } else if (strcmp(method, "textDocument/completion") == 0) {
            handle_completion(id, params);
        } else if (strcmp(method, "textDocument/hover") == 0) {
            handle_hover(id, params);
        } else if (strcmp(method, "textDocument/documentSymbol") == 0) {
            handle_document_symbol(id, params);
        } else if (id) {
            send_response_raw(id, "null");
        }

        json_free(msg);
    }

    return 0;
}
