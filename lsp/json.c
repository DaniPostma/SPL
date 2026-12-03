#include "lsp.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *p;
} Parser;

static void skip_ws(Parser *ps) {
    while (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r') {
        ps->p++;
    }
}

static JsonValue *alloc_val(JsonType type) {
    JsonValue *v = calloc(1, sizeof(JsonValue));
    if (v) v->type = type;
    return v;
}

static JsonValue *parse_value(Parser *ps);

static char *parse_raw_string(Parser *ps) {
    if (*ps->p != '"') return NULL;
    ps->p++;

    size_t cap = 64;
    size_t len = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;

    while (*ps->p && *ps->p != '"') {
        unsigned char c = (unsigned char)*ps->p++;
        if (c == '\\') {
            char esc = *ps->p++;
            if (!esc) {
                free(buf);
                return NULL;
            }
            switch (esc) {
                case '"':  c = '"'; break;
                case '\\': c = '\\'; break;
                case '/':  c = '/'; break;
                case 'b':  c = '\b'; break;
                case 'f':  c = '\f'; break;
                case 'n':  c = '\n'; break;
                case 'r':  c = '\r'; break;
                case 't':  c = '\t'; break;
                case 'u': {
                    unsigned int cp = 0;
                    for (int i = 0; i < 4; i++) {
                        char h = ps->p[i];
                        if (!isxdigit((unsigned char)h)) {
                            free(buf);
                            return NULL;
                        }
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= (unsigned int)(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= (unsigned int)(h - 'a' + 10);
                        else cp |= (unsigned int)(h - 'A' + 10);
                    }
                    ps->p += 4;
                    if (len + 4 >= cap) {
                        cap *= 2;
                        char *nb = realloc(buf, cap);
                        if (!nb) { free(buf); return NULL; }
                        buf = nb;
                    }
                    if (cp < 0x80) {
                        buf[len++] = (char)cp;
                    } else if (cp < 0x800) {
                        buf[len++] = (char)(0xC0 | (cp >> 6));
                        buf[len++] = (char)(0x80 | (cp & 0x3F));
                    } else {
                        buf[len++] = (char)(0xE0 | (cp >> 12));
                        buf[len++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                        buf[len++] = (char)(0x80 | (cp & 0x3F));
                    }
                    continue;
                }
                default:
                    c = (unsigned char)esc;
                    break;
            }
        }
        if (len + 2 >= cap) {
            cap *= 2;
            char *nb = realloc(buf, cap);
            if (!nb) { free(buf); return NULL; }
            buf = nb;
        }
        buf[len++] = (char)c;
    }

    if (*ps->p != '"') {
        free(buf);
        return NULL;
    }
    ps->p++;
    buf[len] = '\0';
    return buf;
}

static JsonValue *parse_array(Parser *ps) {
    ps->p++; /* skip '[' */
    JsonValue *arr = alloc_val(JSON_ARRAY);
    if (!arr) return NULL;

    skip_ws(ps);
    if (*ps->p == ']') {
        ps->p++;
        return arr;
    }

    size_t cap = 8;
    arr->u.array.items = malloc(cap * sizeof(JsonValue *));
    if (!arr->u.array.items) {
        free(arr);
        return NULL;
    }

    while (1) {
        skip_ws(ps);
        JsonValue *item = parse_value(ps);
        if (!item) {
            json_free(arr);
            return NULL;
        }
        if (arr->u.array.count == cap) {
            cap *= 2;
            JsonValue **ni = realloc(arr->u.array.items, cap * sizeof(JsonValue *));
            if (!ni) {
                json_free(item);
                json_free(arr);
                return NULL;
            }
            arr->u.array.items = ni;
        }
        arr->u.array.items[arr->u.array.count++] = item;

        skip_ws(ps);
        if (*ps->p == ',') {
            ps->p++;
        } else if (*ps->p == ']') {
            ps->p++;
            return arr;
        } else {
            json_free(arr);
            return NULL;
        }
    }
}

static JsonValue *parse_object(Parser *ps) {
    ps->p++; /* skip '{' */
    JsonValue *obj = alloc_val(JSON_OBJECT);
    if (!obj) return NULL;

    skip_ws(ps);
    if (*ps->p == '}') {
        ps->p++;
        return obj;
    }

    size_t cap = 8;
    obj->u.object.members = malloc(cap * sizeof(JsonMember));
    if (!obj->u.object.members) {
        free(obj);
        return NULL;
    }

    while (1) {
        skip_ws(ps);
        char *key = parse_raw_string(ps);
        if (!key) {
            json_free(obj);
            return NULL;
        }
        skip_ws(ps);
        if (*ps->p != ':') {
            free(key);
            json_free(obj);
            return NULL;
        }
        ps->p++;
        skip_ws(ps);
        JsonValue *val = parse_value(ps);
        if (!val) {
            free(key);
            json_free(obj);
            return NULL;
        }
        if (obj->u.object.count == cap) {
            cap *= 2;
            JsonMember *nm = realloc(obj->u.object.members, cap * sizeof(JsonMember));
            if (!nm) {
                free(key);
                json_free(val);
                json_free(obj);
                return NULL;
            }
            obj->u.object.members = nm;
        }
        obj->u.object.members[obj->u.object.count].key = key;
        obj->u.object.members[obj->u.object.count].value = val;
        obj->u.object.count++;

        skip_ws(ps);
        if (*ps->p == ',') {
            ps->p++;
        } else if (*ps->p == '}') {
            ps->p++;
            return obj;
        } else {
            json_free(obj);
            return NULL;
        }
    }
}

static JsonValue *parse_value(Parser *ps) {
    skip_ws(ps);
    char c = *ps->p;
    if (c == '"') {
        char *s = parse_raw_string(ps);
        if (!s) return NULL;
        JsonValue *v = alloc_val(JSON_STRING);
        if (!v) { free(s); return NULL; }
        v->u.string = s;
        return v;
    }
    if (c == '{') return parse_object(ps);
    if (c == '[') return parse_array(ps);
    if (strncmp(ps->p, "true", 4) == 0) {
        ps->p += 4;
        JsonValue *v = alloc_val(JSON_BOOL);
        if (v) v->u.boolean = 1;
        return v;
    }
    if (strncmp(ps->p, "false", 5) == 0) {
        ps->p += 5;
        JsonValue *v = alloc_val(JSON_BOOL);
        if (v) v->u.boolean = 0;
        return v;
    }
    if (strncmp(ps->p, "null", 4) == 0) {
        ps->p += 4;
        return alloc_val(JSON_NULL);
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char *end = NULL;
        double num = strtod(ps->p, &end);
        if (end == ps->p) return NULL;
        ps->p = end;
        JsonValue *v = alloc_val(JSON_NUMBER);
        if (v) v->u.number = num;
        return v;
    }
    return NULL;
}

JsonValue *json_parse(const char *src) {
    if (!src) return NULL;
    Parser ps = { src };
    return parse_value(&ps);
}

void json_free(JsonValue *v) {
    if (!v) return;
    switch (v->type) {
        case JSON_STRING:
            free(v->u.string);
            break;
        case JSON_ARRAY:
            for (size_t i = 0; i < v->u.array.count; i++) {
                json_free(v->u.array.items[i]);
            }
            free(v->u.array.items);
            break;
        case JSON_OBJECT:
            for (size_t i = 0; i < v->u.object.count; i++) {
                free(v->u.object.members[i].key);
                json_free(v->u.object.members[i].value);
            }
            free(v->u.object.members);
            break;
        default:
            break;
    }
    free(v);
}

const JsonValue *json_get(const JsonValue *obj, const char *key) {
    if (!obj || obj->type != JSON_OBJECT || !key) return NULL;
    for (size_t i = 0; i < obj->u.object.count; i++) {
        if (strcmp(obj->u.object.members[i].key, key) == 0) {
            return obj->u.object.members[i].value;
        }
    }
    return NULL;
}

const char *json_str(const JsonValue *v) {
    if (!v || v->type != JSON_STRING) return NULL;
    return v->u.string;
}

double json_num(const JsonValue *v, double def) {
    if (!v || v->type != JSON_NUMBER) return def;
    return v->u.number;
}

int json_bool(const JsonValue *v, int def) {
    if (!v || v->type != JSON_BOOL) return def;
    return v->u.boolean;
}

char *json_escape(const char *s) {
    if (!s) s = "";
    size_t len = strlen(s);
    size_t cap = len * 2 + 16;
    char *out = malloc(cap);
    if (!out) return NULL;

    size_t j = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (j + 8 >= cap) {
            cap *= 2;
            char *no = realloc(out, cap);
            if (!no) { free(out); return NULL; }
            out = no;
        }
        switch (c) {
            case '"':  out[j++] = '\\'; out[j++] = '"'; break;
            case '\\': out[j++] = '\\'; out[j++] = '\\'; break;
            case '\b': out[j++] = '\\'; out[j++] = 'b'; break;
            case '\f': out[j++] = '\\'; out[j++] = 'f'; break;
            case '\n': out[j++] = '\\'; out[j++] = 'n'; break;
            case '\r': out[j++] = '\\'; out[j++] = 'r'; break;
            case '\t': out[j++] = '\\'; out[j++] = 't'; break;
            default:
                if (c < 0x20) {
                    j += (size_t)snprintf(out + j, 7, "\\u%04x", c);
                } else {
                    out[j++] = (char)c;
                }
                break;
        }
    }
    out[j] = '\0';
    return out;
}
