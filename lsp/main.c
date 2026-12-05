/* lsp/main.c — spl-lsp: language server for SPL, written in pure C11.
 *
 * Reuses the compiler's own lexer/parser for diagnostics, and the compiler's
 * symbol metadata for completion and hover. Speaks JSON-RPC 2.0 over stdio
 * (LSP 3.x), so it plugs straight into Zed, VS Code, Neovim, Helix, etc.
 *
 * Capabilities:
 *   - textDocument/didOpen + didChange  → publishDiagnostics (real parse errors)
 *   - textDocument/completion           → context-aware (namespace members,
 *                                         spl.* libraries, df.* widgets, keywords)
 *   - textDocument/hover                → docs for keywords/libs/widgets/functions
 *   - shutdown / exit
 */
#include "../src/spl.h"
#include <strings.h>

/* ================= minimal JSON ================= */
typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;

typedef struct J J;
struct J {
    JType t;
    bool b;
    double num;
    char *str;                       /* J_STR */
    J **kids; int n, cap;            /* J_ARR / J_OBJ */
    char **keys;                     /* J_OBJ, parallel to kids */
};

static J *j_new(JType t) { J *j = xmalloc(sizeof(J)); memset(j, 0, sizeof(J)); j->t = t; return j; }
static void j_add(J *j, char *key, J *kid) {
    if (j->n == j->cap) {
        j->cap = j->cap ? j->cap * 2 : 8;
        j->kids = xrealloc(j->kids, (size_t)j->cap * sizeof(J *));
        if (j->t == J_OBJ) j->keys = xrealloc(j->keys, (size_t)j->cap * sizeof(char *));
    }
    if (j->t == J_OBJ) j->keys[j->n] = key;
    j->kids[j->n++] = kid;
}

static const char *jp;   /* parse cursor */
static J *j_parse(void);

static char *j_parse_string_raw(void) {
    if (*jp != '"') return NULL;
    jp++;
    size_t cap = 32, len = 0; char *buf = xmalloc(cap);
    while (*jp && *jp != '"') {
        char c = *jp++;
        if (c == '\\' && *jp) {
            char e = *jp++;
            switch (e) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u': {  /* \uXXXX — decode BMP, emit UTF-8 */
                unsigned cp = 0;
                for (int i = 0; i < 4 && *jp; i++) {
                    char h = *jp++;
                    cp = cp * 16 + (unsigned)(h <= '9' ? h - '0' : (h | 32) - 'a' + 10);
                }
                if (len + 5 >= cap) { cap = (len + 8) * 2; buf = xrealloc(buf, cap); }
                if (cp < 0x80) buf[len++] = (char)cp;
                else if (cp < 0x800) { buf[len++] = (char)(0xC0 | (cp >> 6)); buf[len++] = (char)(0x80 | (cp & 0x3F)); }
                else { buf[len++] = (char)(0xE0 | (cp >> 12)); buf[len++] = (char)(0x80 | ((cp >> 6) & 0x3F)); buf[len++] = (char)(0x80 | (cp & 0x3F)); }
                continue;
            }
            default: c = e; break;
            }
        }
        if (len + 2 >= cap) { cap = (len + 8) * 2; buf = xrealloc(buf, cap); }
        buf[len++] = c;
    }
    if (*jp == '"') jp++;
    buf[len] = 0;
    return buf;
}

static J *j_parse(void) {
    while (*jp == ' ' || *jp == '\t' || *jp == '\n' || *jp == '\r') jp++;
    switch (*jp) {
    case 0: return j_new(J_NULL);
    case 'n': jp += 4; return j_new(J_NULL);
    case 't': jp += 4; { J *j = j_new(J_BOOL); j->b = true; return j; }
    case 'f': jp += 5; return j_new(J_BOOL);
    case '"': { J *j = j_new(J_STR); j->str = j_parse_string_raw(); return j; }
    case '[': {
        jp++;
        J *j = j_new(J_ARR);
        while (*jp == ' ' || *jp == '\n' || *jp == '\r' || *jp == '\t') jp++;
        if (*jp == ']') { jp++; return j; }
        for (;;) {
            j_add(j, NULL, j_parse());
            while (*jp == ' ' || *jp == '\n' || *jp == '\r' || *jp == '\t') jp++;
            if (*jp == ',') { jp++; continue; }
            if (*jp == ']') jp++;
            break;
        }
        return j;
    }
    case '{': {
        jp++;
        J *j = j_new(J_OBJ);
        while (*jp == ' ' || *jp == '\n' || *jp == '\r' || *jp == '\t') jp++;
        if (*jp == '}') { jp++; return j; }
        for (;;) {
            while (*jp == ' ' || *jp == '\n' || *jp == '\r' || *jp == '\t') jp++;
            char *k = j_parse_string_raw();
            while (*jp == ' ' || *jp == ':' || *jp == '\n' || *jp == '\r') jp++;
            j_add(j, k, j_parse());
            while (*jp == ' ' || *jp == '\n' || *jp == '\r' || *jp == '\t') jp++;
            if (*jp == ',') { jp++; continue; }
            if (*jp == '}') jp++;
            break;
        }
        return j;
    }
    default: {
        J *j = j_new(J_NUM);
        j->num = strtod(jp, (char **)&jp);
        return j;
    }
    }
}

static J *j_get(J *j, const char *key) {
    if (!j || j->t != J_OBJ) return NULL;
    for (int i = 0; i < j->n; i++)
        if (j->keys[i] && !strcmp(j->keys[i], key)) return j->kids[i];
    return NULL;
}
static const char *j_str(J *j, const char *key) { J *k = j_get(j, key); return k && k->t == J_STR ? k->str : NULL; }
static int j_num(J *j, const char *key, int def) { J *k = j_get(j, key); return k && k->t == J_NUM ? (int)k->num : def; }

/* ================= JSON output helpers ================= */
static char *json_escape(const char *s) {
    size_t cap = strlen(s) * 2 + 8, len = 0;
    char *out = xmalloc(cap);
    for (const char *c = s; *c; c++) {
        if (*c == '"' || *c == '\\') out[len++] = '\\';
        else if (*c == '\n') { out[len++] = '\\'; out[len++] = 'n'; continue; }
        else if (*c == '\t') { out[len++] = '\\'; out[len++] = 't'; continue; }
        else if (*c == '\r') { out[len++] = '\\'; out[len++] = 'r'; continue; }
        out[len++] = *c;
    }
    out[len] = 0;
    return out;
}

static void msg_send(const char *json) {
    fprintf(stdout, "Content-Length: %zu\r\n\r\n%s", strlen(json), json);
    fflush(stdout);
}

/* ================= document store ================= */
#define MAX_DOCS 64
static struct { char uri[512]; char *text; } g_docs[MAX_DOCS];
static int g_ndocs = 0;

static char *doc_get(const char *uri) {
    for (int i = 0; i < g_ndocs; i++)
        if (!strcmp(g_docs[i].uri, uri)) return g_docs[i].text;
    return NULL;
}
static void doc_set(const char *uri, const char *text) {
    for (int i = 0; i < g_ndocs; i++) {
        if (!strcmp(g_docs[i].uri, uri)) { free(g_docs[i].text); g_docs[i].text = xstrdup(text); return; }
    }
    if (g_ndocs < MAX_DOCS) {
        snprintf(g_docs[g_ndocs].uri, sizeof(g_docs[g_ndocs].uri), "%s", uri);
        g_docs[g_ndocs].text = xstrdup(text);
        g_ndocs++;
    }
}

/* ================= diagnostics ================= */
static void publish_diagnostics(const char *uri, const char *text) {
    SplParseDiag diags[64];
    int nd = 0;
    parse_source_ex(text, uri, diags, 64, &nd);

    char *out = xmalloc(1 << 17);
    size_t cap = 1 << 17;
    size_t len = (size_t)snprintf(out, cap,
        "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":\"");
    {
        char *eu = json_escape(uri);
        size_t ul = strlen(eu);
        memcpy(out + len, eu, ul); len += ul;
        free(eu);
        len += (size_t)snprintf(out + len, cap - len, "\",\"diagnostics\":[");
    }
    for (int i = 0; i < nd; i++) {
        int line = diags[i].line > 0 ? diags[i].line - 1 : 0;
        len += (size_t)snprintf(out + len, cap - len,
            "%s{\"range\":{\"start\":{\"line\":%d,\"character\":0},\"end\":{\"line\":%d,\"character\":0}},"
            "\"severity\":1,\"source\":\"splc\",\"message\":\"",
            i ? "," : "", line, line);
        char *em = json_escape(diags[i].msg);
        size_t ml = strlen(em);
        memcpy(out + len, em, ml); len += ml;
        free(em);
        len += (size_t)snprintf(out + len, cap - len, "\"}");
    }
    len += (size_t)snprintf(out + len, cap - len, "]}}");
    out[len] = 0;
    msg_send(out);
    free(out);
}

/* ================= completion ================= */
static const struct { const char *ns; const char *members; } g_ns_table[] = {
    {"str",   "len,upper,lower,trim,split,join,contains,starts_with,ends_with,replace,substr,index_of,repeat,count"},
    {"math",  "sin,cos,tan,sqrt,pow,abs,floor,ceil,round,min,max,clamp,rand,randint,sign,log,exp,hypot,PI,E"},
    {"list",  "len,push,pop,reverse,contains,index_of,sort,slice,first,last"},
    {"map",   "keys,values,has,del"},
    {"time",  "now,now_ms,sleep,format"},
    {"fs",    "exists,read,write,append,remove"},
    {"sys",   "exit,args,env"},
    {NULL, NULL}
};

static const char *g_keywords = "df,if,else,while,for,in,return,true,false,null,import,to";
static const char *g_widgets  = "Window,Button,Label,Input,Box,Row,Col,Slider,Check,Canvas,Textarea,Dropdown,Progress,Tabs,Modal,Alert";
static const char *g_spl_libs = "colors,backgrounds,animations,icons,audio,net,storage,crypto,charts";

static void emit_item(char *out, size_t *len, size_t cap, int *count,
                      const char *label, int kind, const char *detail, const char *doc) {
    *len += (size_t)snprintf(out + *len, cap - *len, "%s{\"label\":\"%s\",\"kind\":%d",
                             (*count)++ ? "," : "", label, kind);
    if (detail) {
        char *d = json_escape(detail);
        *len += (size_t)snprintf(out + *len, cap - *len, ",\"detail\":\"%s\"", d);
        free(d);
    }
    if (doc) {
        char *d = json_escape(doc);
        *len += (size_t)snprintf(out + *len, cap - *len, ",\"documentation\":\"%s\"", d);
        free(d);
    }
    out[(*len)++] = '}';
}

/* returns malloc'd completion JSON (the "result" value) or NULL */
static char *completion_for(const char *text, int line, int character) {
    /* find the line */
    const char *ls = text;
    int ln = 0;
    while (ln < line && *ls) { if (*ls == '\n') ln++; ls++; }
    const char *le = ls;
    while (*le && *le != '\n') le++;
    size_t ll = (size_t)(le - ls);
    int col = character <= (int)ll ? character : (int)ll;

    /* word prefix (letters, digits, _, .) before cursor */
    int ws = col;
    while (ws > 0 && (isalnum((unsigned char)ls[ws - 1]) || ls[ws - 1] == '_' || ls[ws - 1] == '.'))
        ws--;
    char prefix[256] = {0};
    size_t pl = (size_t)(col - ws);
    if (pl >= sizeof(prefix)) return NULL;
    memcpy(prefix, ls + ws, pl);

    char *out = xmalloc(1 << 17);
    size_t cap = 1 << 17;
    size_t len = (size_t)snprintf(out, cap, "{\"isIncomplete\":false,\"items\":[");
    int count = 0;

    /* namespace member completion: "str." etc. */
    const char *dot = strrchr(prefix, '.');
    if (dot) {
        char ns[64] = {0};
        size_t nl = (size_t)(dot - prefix);
        if (nl > 0 && nl < sizeof(ns)) memcpy(ns, prefix, nl);
        if (!strcmp(ns, "spl")) {
            char libs[512]; snprintf(libs, sizeof(libs), "%s,%s", g_spl_libs, g_widgets);
            for (char *m = strtok(libs, ","); m; m = strtok(NULL, ","))
                emit_item(out, &len, cap, &count, m, 9, "spl.* member", NULL);
        } else {
            for (int i = 0; g_ns_table[i].ns; i++) {
                if (strcmp(g_ns_table[i].ns, ns)) continue;
                char members[512]; snprintf(members, sizeof(members), "%s", g_ns_table[i].members);
                const SplSymbolInfo *nsinfo = spl_lookup_ns(ns);
                for (char *m = strtok(members, ","); m; m = strtok(NULL, ","))
                    emit_item(out, &len, cap, &count, m, 3, nsinfo ? nsinfo->doc : ns, NULL);
            }
        }
    } else {
        char kw[256]; snprintf(kw, sizeof(kw), "%s", g_keywords);
        for (char *m = strtok(kw, ","); m; m = strtok(NULL, ","))
            emit_item(out, &len, cap, &count, m, 14, "keyword", NULL);
        char nsb[128]; snprintf(nsb, sizeof(nsb), "str,math,list,map,time,fs,sys,spl,df");
        for (char *m = strtok(nsb, ","); m; m = strtok(NULL, ","))
            emit_item(out, &len, cap, &count, m, 9, "namespace", NULL);
        char wg[256]; snprintf(wg, sizeof(wg), "%s", g_widgets);
        for (char *m = strtok(wg, ","); m; m = strtok(NULL, ","))
            emit_item(out, &len, cap, &count, m, 4, "df.* widget", NULL);
        char gb[64]; snprintf(gb, sizeof(gb), "print,println,len,num,str");
        for (char *m = strtok(gb, ","); m; m = strtok(NULL, ","))
            emit_item(out, &len, cap, &count, m, 3, "built-in function", NULL);
    }
    len += (size_t)snprintf(out + len, cap - len, "]}");
    out[len] = 0;
    return out;
}

/* ================= hover ================= */
static char *hover_for(const char *text, int line, int character) {
    const char *ls = text;
    int ln = 0;
    while (ln < line && *ls) { if (*ls == '\n') ln++; ls++; }
    const char *le = ls;
    while (*le && *le != '\n') le++;
    size_t ll = (size_t)(le - ls);
    if (character >= (int)ll) return NULL;
    int ws = character, we = character;
    while (ws > 0 && (isalnum((unsigned char)ls[ws - 1]) || ls[ws - 1] == '_' || ls[ws - 1] == '.')) ws--;
    while (we < (int)ll && (isalnum((unsigned char)ls[we]) || ls[we] == '_' || ls[we] == '.')) we++;
    if (we <= ws) return NULL;
    char word[256] = {0};
    size_t wl = (size_t)(we - ws);
    if (wl >= sizeof(word)) return NULL;
    memcpy(word, ls + ws, wl);

    /* strip dotted prefix down to the last known segment */
    const SplSymbolInfo *info = spl_lookup_symbol(word);
    char display[256], kind[32];
    snprintf(display, sizeof(display), "%s", word);
    snprintf(kind, sizeof(kind), "%s", info ? info->kind : "");
    if (!info) {
        char *last = word;
        for (char *c = word; *c; c++) if (*c == '.') last = c + 1;
        info = spl_lookup_symbol(last);
        if (info) { snprintf(display, sizeof(display), "%s", last); snprintf(kind, sizeof(kind), "%s", info->kind); }
    }
    if (!info) {
        /* dotted namespace member: str.upper -> str.* docs */
        char ns[64] = {0};
        const char *dot = strrchr(word, '.');
        if (dot) {
            size_t nl = (size_t)(dot - word);
            if (nl > 0 && nl < sizeof(ns)) memcpy(ns, word, nl);
            const SplSymbolInfo *nsinfo = spl_lookup_ns(ns);
            if (nsinfo) {
                snprintf(display, sizeof(display), "%s", word);
                snprintf(kind, sizeof(kind), "member of %s", ns);
                info = nsinfo;
            }
        }
    }
    if (!info) return NULL;

    char *name = json_escape(display);
    char *doc = json_escape(info->doc);
    char *out = xmalloc(4096);
    snprintf(out, 4096,
        "{\"contents\":{\"kind\":\"markdown\",\"value\":\"**%s** *%s*\\n\\n%s\"}}",
        name, kind, doc);
    free(name);
    free(doc);
    return out;
}

/* ================= main loop ================= */
static char *read_message(void) {
    static char buf[1 << 20];
    size_t content_len = 0;
    for (;;) {
        if (!fgets(buf, 1 << 16, stdin)) return NULL;
        if (!strcmp(buf, "\r\n") || !strcmp(buf, "\n")) break;
        if (!strncasecmp(buf, "Content-Length:", 15))
            content_len = (size_t)strtoul(buf + 15, NULL, 10);
    }
    if (!content_len || content_len >= sizeof(buf)) return NULL;
    size_t got = fread(buf, 1, content_len, stdin);
    if (got < content_len) return NULL;
    buf[got] = 0;
    return buf;
}

int main(void) {
    bool shutdown_req = false;
    while (!shutdown_req) {
        char *body = read_message();
        if (!body) break;
        jp = body;
        J *msg = j_parse();
        if (!msg) continue;
        const char *method = j_str(msg, "method");
        J *id = j_get(msg, "id");
        J *params = j_get(msg, "params");

        if (!method) continue;   /* response to our requests — none sent, ignore */

        if (!strcmp(method, "initialize") && id) {
            char caps[512];
            snprintf(caps, sizeof(caps),
                "{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":"
                "{\"capabilities\":{"
                "\"textDocumentSync\":1,"
                "\"completionProvider\":{\"triggerCharacters\":[\".\"]},"
                "\"hoverProvider\":true"
                "},\"serverInfo\":{\"name\":\"spl-lsp\",\"version\":\"1.0\"}}}",
                id->t == J_NUM ? (int)id->num : 0);
            msg_send(caps);
        } else if (!strcmp(method, "shutdown") && id) {
            char resp[128];
            snprintf(resp, sizeof(resp), "{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":null}",
                     id->t == J_NUM ? (int)id->num : 0);
            msg_send(resp);
            shutdown_req = true;
        } else if (!strcmp(method, "exit")) {
            break;
        } else if (!strcmp(method, "textDocument/didOpen") || !strcmp(method, "textDocument/didChange")) {
            J *td = j_get(params, "textDocument");
            if (!td) continue;
            const char *uri = j_str(td, "uri");
            const char *text = j_str(td, "text");
            if (!strcmp(method, "textDocument/didChange")) {
                J *content = j_get(params, "contentChanges");
                if (content && content->n > 0 && content->kids[0]->t == J_OBJ)
                    text = j_str(content->kids[0], "text");
            }
            if (uri && text) {
                doc_set(uri, text);
                publish_diagnostics(uri, text);
            }
        } else if (!strcmp(method, "textDocument/completion") && id) {
            J *td = j_get(params, "textDocument");
            J *pos = j_get(params, "position");
            char *result = NULL;
            if (td && pos) {
                const char *uri = j_str(td, "uri");
                const char *text = doc_get(uri);
                if (!text) text = j_str(td, "text");
                if (text)
                    result = completion_for(text, j_num(pos, "line", 0), j_num(pos, "character", 0));
            }
            char pre[64];
            snprintf(pre, sizeof(pre), "{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":",
                     id->t == J_NUM ? (int)id->num : 0);
            char *full = xmalloc(strlen(pre) + (result ? strlen(result) : 6) + 4);
            strcpy(full, pre);
            strcat(full, result ? result : "null");
            strcat(full, "}");
            msg_send(full);
            free(full);
            free(result);
        } else if (!strcmp(method, "textDocument/hover") && id) {
            J *td = j_get(params, "textDocument");
            J *pos = j_get(params, "position");
            char *result = NULL;
            if (td && pos) {
                const char *uri = j_str(td, "uri");
                const char *text = doc_get(uri);
                if (!text) text = j_str(td, "text");
                if (text)
                    result = hover_for(text, j_num(pos, "line", 0), j_num(pos, "character", 0));
            }
            char pre[64];
            snprintf(pre, sizeof(pre), "{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":",
                     id->t == J_NUM ? (int)id->num : 0);
            char *full = xmalloc(strlen(pre) + (result ? strlen(result) : 6) + 4);
            strcpy(full, pre);
            strcat(full, result ? result : "null");
            strcat(full, "}");
            msg_send(full);
            free(full);
            free(result);
        }
        /* unhandled notifications are ignored */
    }
    return 0;
}
