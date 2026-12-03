#ifndef SPL_LSP_H
#define SPL_LSP_H

#include <stddef.h>

typedef enum {
    JSON_NULL,
    JSON_BOOL,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT
} JsonType;

typedef struct JsonValue JsonValue;

typedef struct {
    char *key;
    JsonValue *value;
} JsonMember;

struct JsonValue {
    JsonType type;
    union {
        int boolean;
        double number;
        char *string;
        struct {
            JsonValue **items;
            size_t count;
        } array;
        struct {
            JsonMember *members;
            size_t count;
        } object;
    } u;
};

/* JSON parsing and helpers (json.c) */
JsonValue *json_parse(const char *src);
void json_free(JsonValue *v);
const JsonValue *json_get(const JsonValue *obj, const char *key);
const char *json_str(const JsonValue *v);
double json_num(const JsonValue *v, double def);
int json_bool(const JsonValue *v, int def);
char *json_escape(const char *s);

/* Package & SPL alias completion/hover (pkg_complete.c) */
typedef void (*LspCompletionEmitFn)(void *ctx, const char *label, const char *insert_text,
                                    int kind, const char *detail, const char *doc);
int pkg_complete(const char *text, size_t offset, LspCompletionEmitFn emit, void *ctx);
int pkg_hover(const char *text, const char *word, const char **detail_out, const char **doc_out);
void spl_lsp_get_expanded_completions(LspCompletionEmitFn emit, void *ctx);

#endif /* SPL_LSP_H */
