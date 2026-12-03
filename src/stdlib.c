#define _POSIX_C_SOURCE 200809L

#include "stdlib_spl.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifndef M_E
#define M_E 2.71828182845904523536
#endif

static int g_argc = 0;
static char **g_argv = NULL;

void spl_stdlib_set_args(int argc, char **argv) {
    g_argc = argc;
    g_argv = argv;
}

static bool as_number(SplValue v, double *out) {
    if (v.type == VAL_INT) {
        *out = (double)v.as.int_val;
        return true;
    }
    if (v.type == VAL_FLOAT) {
        *out = v.as.float_val;
        return true;
    }
    return false;
}

/* ---------------- print / println ---------------- */

static SplValue std_print(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    for (int i = 0; i < argc; i++) {
        if (i > 0) putchar(' ');
        spl_val_print(args[i]);
    }
    fflush(stdout);
    return spl_val_null();
}

static SplValue std_println(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    for (int i = 0; i < argc; i++) {
        if (i > 0) putchar(' ');
        spl_val_print(args[i]);
    }
    putchar('\n');
    fflush(stdout);
    return spl_val_null();
}

/* ---------------- math ---------------- */

#define MATH_UNARY(name, fn)                                                   \
    static SplValue std_math_##name(SplVM *vm, int argc, SplValue *args) {     \
        double x = 0.0;                                                        \
        if (argc < 1 || !as_number(args[0], &x)) {                             \
            spl_vm_set_error(vm, "math." #name "() expects a number");         \
            return spl_val_null();                                             \
        }                                                                      \
        return spl_val_float(fn(x));                                           \
    }

MATH_UNARY(sin, sin)
MATH_UNARY(cos, cos)
MATH_UNARY(tan, tan)
MATH_UNARY(asin, asin)
MATH_UNARY(acos, acos)
MATH_UNARY(atan, atan)
MATH_UNARY(sqrt, sqrt)
MATH_UNARY(exp, exp)
MATH_UNARY(log, log)
MATH_UNARY(log10, log10)
MATH_UNARY(floor, floor)
MATH_UNARY(ceil, ceil)
MATH_UNARY(round, round)

static SplValue std_math_atan2(SplVM *vm, int argc, SplValue *args) {
    double y = 0.0, x = 0.0;
    if (argc < 2 || !as_number(args[0], &y) || !as_number(args[1], &x)) {
        spl_vm_set_error(vm, "math.atan2(y, x) expects two numbers");
        return spl_val_null();
    }
    return spl_val_float(atan2(y, x));
}

static SplValue std_math_pow(SplVM *vm, int argc, SplValue *args) {
    double x = 0.0, y = 0.0;
    if (argc < 2 || !as_number(args[0], &x) || !as_number(args[1], &y)) {
        spl_vm_set_error(vm, "math.pow(x, y) expects two numbers");
        return spl_val_null();
    }
    return spl_val_float(pow(x, y));
}

static SplValue std_math_abs(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1) {
        spl_vm_set_error(vm, "math.abs() expects a number");
        return spl_val_null();
    }
    if (args[0].type == VAL_INT) {
        int64_t v = args[0].as.int_val;
        return spl_val_int(v < 0 ? -v : v);
    }
    if (args[0].type == VAL_FLOAT) {
        return spl_val_float(fabs(args[0].as.float_val));
    }
    spl_vm_set_error(vm, "math.abs() expects a number");
    return spl_val_null();
}

static SplValue std_math_min(SplVM *vm, int argc, SplValue *args) {
    double a = 0.0, b = 0.0;
    if (argc < 2 || !as_number(args[0], &a) || !as_number(args[1], &b)) {
        spl_vm_set_error(vm, "math.min(a, b) expects two numbers");
        return spl_val_null();
    }
    if (args[0].type == VAL_INT && args[1].type == VAL_INT) {
        return spl_val_int(args[0].as.int_val < args[1].as.int_val ? args[0].as.int_val : args[1].as.int_val);
    }
    return spl_val_float(a < b ? a : b);
}

static SplValue std_math_max(SplVM *vm, int argc, SplValue *args) {
    double a = 0.0, b = 0.0;
    if (argc < 2 || !as_number(args[0], &a) || !as_number(args[1], &b)) {
        spl_vm_set_error(vm, "math.max(a, b) expects two numbers");
        return spl_val_null();
    }
    if (args[0].type == VAL_INT && args[1].type == VAL_INT) {
        return spl_val_int(args[0].as.int_val > args[1].as.int_val ? args[0].as.int_val : args[1].as.int_val);
    }
    return spl_val_float(a > b ? a : b);
}

static SplValue std_math_clamp(SplVM *vm, int argc, SplValue *args) {
    double x = 0.0, lo = 0.0, hi = 0.0;
    if (argc < 3 || !as_number(args[0], &x) || !as_number(args[1], &lo) || !as_number(args[2], &hi)) {
        spl_vm_set_error(vm, "math.clamp(x, min, max) expects three numbers");
        return spl_val_null();
    }
    if (x < lo) x = lo;
    if (x > hi) x = hi;
    return spl_val_float(x);
}

static SplValue std_math_rand(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    (void)argc;
    (void)args;
    return spl_val_float((double)rand() / ((double)RAND_MAX + 1.0));
}

static SplValue std_math_randint(SplVM *vm, int argc, SplValue *args) {
    if (argc < 2 || args[0].type != VAL_INT || args[1].type != VAL_INT) {
        spl_vm_set_error(vm, "math.randint(min, max) expects two integers");
        return spl_val_null();
    }
    int64_t lo = args[0].as.int_val;
    int64_t hi = args[1].as.int_val;
    if (lo > hi) {
        int64_t tmp = lo;
        lo = hi;
        hi = tmp;
    }
    int64_t span = hi - lo + 1;
    return spl_val_int(lo + (rand() % span));
}

static SplValue std_math_seed(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_INT) {
        spl_vm_set_error(vm, "math.seed(n) expects an integer");
        return spl_val_null();
    }
    srand((unsigned int)args[0].as.int_val);
    return spl_val_null();
}

/* ---------------- time ---------------- */

static SplValue std_time_now(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    (void)argc;
    (void)args;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return spl_val_float((double)ts.tv_sec + (double)ts.tv_nsec / 1e9);
}

static SplValue std_time_now_ms(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    (void)argc;
    (void)args;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return spl_val_int((int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000));
}

static SplValue std_time_sleep(SplVM *vm, int argc, SplValue *args) {
    double secs = 0.0;
    if (argc < 1 || !as_number(args[0], &secs) || secs < 0.0) {
        spl_vm_set_error(vm, "time.sleep(seconds) expects a non-negative number");
        return spl_val_null();
    }
    struct timespec req;
    req.tv_sec = (time_t)secs;
    req.tv_nsec = (long)((secs - (double)req.tv_sec) * 1e9);
    nanosleep(&req, NULL);
    return spl_val_null();
}

static SplValue std_time_format(SplVM *vm, int argc, SplValue *args) {
    time_t t = time(NULL);
    const char *fmt = "%Y-%m-%d %H:%M:%S";
    if (argc >= 1) {
        double ts = 0.0;
        if (!as_number(args[0], &ts)) {
            spl_vm_set_error(vm, "time.format(timestamp, [fmt]) expects a number");
            return spl_val_null();
        }
        t = (time_t)ts;
    }
    if (argc >= 2 && args[1].type == VAL_STRING) {
        fmt = args[1].as.str_val->data;
    }
    struct tm tm_info;
    localtime_r(&t, &tm_info);
    char buf[128];
    size_t n = strftime(buf, sizeof(buf), fmt, &tm_info);
    return spl_val_string(buf, n);
}

/* ---------------- fs ---------------- */

static SplValue std_fs_exists(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "fs.exists(path) expects a string");
        return spl_val_bool(false);
    }
    FILE *f = fopen(args[0].as.str_val->data, "rb");
    if (f) {
        fclose(f);
        return spl_val_bool(true);
    }
    return spl_val_bool(false);
}

static SplValue std_fs_read(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "fs.read(path) expects a string");
        return spl_val_null();
    }
    FILE *f = fopen(args[0].as.str_val->data, "rb");
    if (!f) {
        return spl_val_null();
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return spl_val_null();
    }
    long size = ftell(f);
    if (size < 0) {
        fclose(f);
        return spl_val_null();
    }
    rewind(f);
    char *buf = malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        return spl_val_null();
    }
    size_t n = fread(buf, 1, (size_t)size, f);
    buf[n] = '\0';
    fclose(f);
    SplValue res = spl_val_string(buf, n);
    free(buf);
    return res;
}

static SplValue std_fs_write_mode(SplVM *vm, int argc, SplValue *args, const char *mode, const char *fn_name) {
    if (argc < 2 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "fs.%s(path, content) expects a path string", fn_name);
        return spl_val_bool(false);
    }
    FILE *f = fopen(args[0].as.str_val->data, mode);
    if (!f) {
        return spl_val_bool(false);
    }
    char *content = spl_val_to_cstr(args[1]);
    size_t len = strlen(content);
    size_t written = fwrite(content, 1, len, f);
    free(content);
    fclose(f);
    return spl_val_bool(written == len);
}

static SplValue std_fs_write(SplVM *vm, int argc, SplValue *args) {
    return std_fs_write_mode(vm, argc, args, "wb", "write");
}

static SplValue std_fs_append(SplVM *vm, int argc, SplValue *args) {
    return std_fs_write_mode(vm, argc, args, "ab", "append");
}

static SplValue std_fs_remove(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "fs.remove(path) expects a string");
        return spl_val_bool(false);
    }
    return spl_val_bool(remove(args[0].as.str_val->data) == 0);
}

/* ---------------- str ---------------- */

static SplValue std_str_len(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "str.len(s) expects a string");
        return spl_val_int(0);
    }
    return spl_val_int((int64_t)args[0].as.str_val->len);
}

static SplValue std_str_upper(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "str.upper(s) expects a string");
        return spl_val_null();
    }
    SplString *s = args[0].as.str_val;
    char *buf = malloc(s->len + 1);
    for (size_t i = 0; i < s->len; i++) {
        buf[i] = (char)toupper((unsigned char)s->data[i]);
    }
    buf[s->len] = '\0';
    SplValue res = spl_val_string(buf, s->len);
    free(buf);
    return res;
}

static SplValue std_str_lower(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "str.lower(s) expects a string");
        return spl_val_null();
    }
    SplString *s = args[0].as.str_val;
    char *buf = malloc(s->len + 1);
    for (size_t i = 0; i < s->len; i++) {
        buf[i] = (char)tolower((unsigned char)s->data[i]);
    }
    buf[s->len] = '\0';
    SplValue res = spl_val_string(buf, s->len);
    free(buf);
    return res;
}

static SplValue std_str_trim(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "str.trim(s) expects a string");
        return spl_val_null();
    }
    SplString *s = args[0].as.str_val;
    size_t start = 0;
    size_t end = s->len;
    while (start < end && isspace((unsigned char)s->data[start])) start++;
    while (end > start && isspace((unsigned char)s->data[end - 1])) end--;
    return spl_val_string(s->data + start, end - start);
}

static SplValue std_str_split(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "str.split(s, [delim]) expects a string");
        return spl_val_null();
    }
    const char *s = args[0].as.str_val->data;
    size_t slen = args[0].as.str_val->len;
    const char *delim = (argc >= 2 && args[1].type == VAL_STRING) ? args[1].as.str_val->data : " ";
    size_t dlen = strlen(delim);

    SplValue list = spl_val_list();
    if (dlen == 0) {
        for (size_t i = 0; i < slen; i++) {
            SplValue ch = spl_val_string(s + i, 1);
            spl_list_push(list, ch);
            spl_val_release(ch);
        }
        return list;
    }

    const char *cur = s;
    const char *found;
    while ((found = strstr(cur, delim)) != NULL) {
        SplValue part = spl_val_string(cur, (size_t)(found - cur));
        spl_list_push(list, part);
        spl_val_release(part);
        cur = found + dlen;
    }
    SplValue tail = spl_val_cstr(cur);
    spl_list_push(list, tail);
    spl_val_release(tail);
    return list;
}

static SplValue std_str_join(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_LIST) {
        spl_vm_set_error(vm, "str.join(list, [sep]) expects a list");
        return spl_val_null();
    }
    const char *sep = (argc >= 2 && args[1].type == VAL_STRING) ? args[1].as.str_val->data : "";
    size_t sep_len = strlen(sep);
    size_t n = spl_list_len(args[0]);

    size_t cap = 64;
    size_t len = 0;
    char *buf = malloc(cap);
    buf[0] = '\0';

    for (size_t i = 0; i < n; i++) {
        if (i > 0 && sep_len > 0) {
            while (len + sep_len + 1 > cap) {
                cap *= 2;
                buf = realloc(buf, cap);
            }
            memcpy(buf + len, sep, sep_len);
            len += sep_len;
        }
        SplValue item = spl_list_get(args[0], i);
        char *s = spl_val_to_cstr(item);
        spl_val_release(item);
        size_t slen = strlen(s);
        while (len + slen + 1 > cap) {
            cap *= 2;
            buf = realloc(buf, cap);
        }
        memcpy(buf + len, s, slen);
        len += slen;
        free(s);
    }
    buf[len] = '\0';
    SplValue res = spl_val_string(buf, len);
    free(buf);
    return res;
}

static SplValue std_str_contains(SplVM *vm, int argc, SplValue *args) {
    if (argc < 2 || args[0].type != VAL_STRING || args[1].type != VAL_STRING) {
        spl_vm_set_error(vm, "str.contains(s, sub) expects two strings");
        return spl_val_bool(false);
    }
    return spl_val_bool(strstr(args[0].as.str_val->data, args[1].as.str_val->data) != NULL);
}

static SplValue std_str_starts_with(SplVM *vm, int argc, SplValue *args) {
    if (argc < 2 || args[0].type != VAL_STRING || args[1].type != VAL_STRING) {
        spl_vm_set_error(vm, "str.starts_with(s, prefix) expects two strings");
        return spl_val_bool(false);
    }
    SplString *s = args[0].as.str_val;
    SplString *p = args[1].as.str_val;
    if (p->len > s->len) return spl_val_bool(false);
    return spl_val_bool(memcmp(s->data, p->data, p->len) == 0);
}

static SplValue std_str_ends_with(SplVM *vm, int argc, SplValue *args) {
    if (argc < 2 || args[0].type != VAL_STRING || args[1].type != VAL_STRING) {
        spl_vm_set_error(vm, "str.ends_with(s, suffix) expects two strings");
        return spl_val_bool(false);
    }
    SplString *s = args[0].as.str_val;
    SplString *p = args[1].as.str_val;
    if (p->len > s->len) return spl_val_bool(false);
    return spl_val_bool(memcmp(s->data + (s->len - p->len), p->data, p->len) == 0);
}

static SplValue std_str_replace(SplVM *vm, int argc, SplValue *args) {
    if (argc < 3 || args[0].type != VAL_STRING || args[1].type != VAL_STRING || args[2].type != VAL_STRING) {
        spl_vm_set_error(vm, "str.replace(s, old, new) expects three strings");
        return spl_val_null();
    }
    const char *s = args[0].as.str_val->data;
    const char *old_s = args[1].as.str_val->data;
    const char *new_s = args[2].as.str_val->data;
    size_t old_len = args[1].as.str_val->len;
    size_t new_len = args[2].as.str_val->len;
    if (old_len == 0) return spl_val_retain(args[0]);

    size_t cap = args[0].as.str_val->len + 32;
    size_t len = 0;
    char *buf = malloc(cap);
    const char *cur = s;
    const char *found;
    while ((found = strstr(cur, old_s)) != NULL) {
        size_t chunk = (size_t)(found - cur);
        while (len + chunk + new_len + 1 > cap) {
            cap *= 2;
            buf = realloc(buf, cap);
        }
        memcpy(buf + len, cur, chunk);
        len += chunk;
        memcpy(buf + len, new_s, new_len);
        len += new_len;
        cur = found + old_len;
    }
    size_t tail = strlen(cur);
    while (len + tail + 1 > cap) {
        cap *= 2;
        buf = realloc(buf, cap);
    }
    memcpy(buf + len, cur, tail);
    len += tail;
    buf[len] = '\0';
    SplValue res = spl_val_string(buf, len);
    free(buf);
    return res;
}

static SplValue std_str_substr(SplVM *vm, int argc, SplValue *args) {
    if (argc < 2 || args[0].type != VAL_STRING || args[1].type != VAL_INT) {
        spl_vm_set_error(vm, "str.substr(s, start, [len]) expects (string, int, [int])");
        return spl_val_null();
    }
    SplString *s = args[0].as.str_val;
    int64_t start = args[1].as.int_val;
    if (start < 0) start = 0;
    if ((size_t)start >= s->len) return spl_val_string("", 0);
    size_t avail = s->len - (size_t)start;
    size_t count = avail;
    if (argc >= 3 && args[2].type == VAL_INT) {
        int64_t req = args[2].as.int_val;
        if (req < 0) req = 0;
        if ((size_t)req < avail) count = (size_t)req;
    }
    return spl_val_string(s->data + start, count);
}

/* ---------------- list ---------------- */

static SplValue std_list_len(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_LIST) {
        spl_vm_set_error(vm, "list.len(lst) expects a list");
        return spl_val_int(0);
    }
    return spl_val_int((int64_t)spl_list_len(args[0]));
}

static SplValue std_list_push(SplVM *vm, int argc, SplValue *args) {
    if (argc < 2 || args[0].type != VAL_LIST) {
        spl_vm_set_error(vm, "list.push(lst, val) expects a list and a value");
        return spl_val_null();
    }
    spl_list_push(args[0], args[1]);
    return spl_val_retain(args[0]);
}

static SplValue std_list_pop(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_LIST) {
        spl_vm_set_error(vm, "list.pop(lst) expects a list");
        return spl_val_null();
    }
    return spl_list_pop(args[0]);
}

static SplValue std_list_map(SplVM *vm, int argc, SplValue *args) {
    if (argc < 2 || args[0].type != VAL_LIST) {
        spl_vm_set_error(vm, "list.map(lst, fn) expects a list and a function");
        return spl_val_null();
    }
    SplValue out = spl_val_list();
    size_t n = spl_list_len(args[0]);
    for (size_t i = 0; i < n; i++) {
        SplValue item = spl_list_get(args[0], i);
        SplValue mapped = spl_vm_call(vm, args[1], 1, &item);
        spl_val_release(item);
        if (spl_vm_had_error(vm)) {
            spl_val_release(mapped);
            spl_val_release(out);
            return spl_val_null();
        }
        spl_list_push(out, mapped);
        spl_val_release(mapped);
    }
    return out;
}

static SplValue std_list_filter(SplVM *vm, int argc, SplValue *args) {
    if (argc < 2 || args[0].type != VAL_LIST) {
        spl_vm_set_error(vm, "list.filter(lst, fn) expects a list and a function");
        return spl_val_null();
    }
    SplValue out = spl_val_list();
    size_t n = spl_list_len(args[0]);
    for (size_t i = 0; i < n; i++) {
        SplValue item = spl_list_get(args[0], i);
        SplValue keep = spl_vm_call(vm, args[1], 1, &item);
        if (spl_vm_had_error(vm)) {
            spl_val_release(item);
            spl_val_release(keep);
            spl_val_release(out);
            return spl_val_null();
        }
        if (spl_val_is_truthy(keep)) {
            spl_list_push(out, item);
        }
        spl_val_release(keep);
        spl_val_release(item);
    }
    return out;
}

static SplValue std_list_reverse(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_LIST) {
        spl_vm_set_error(vm, "list.reverse(lst) expects a list");
        return spl_val_null();
    }
    SplValue out = spl_val_list();
    size_t n = spl_list_len(args[0]);
    for (size_t i = n; i > 0; i--) {
        SplValue item = spl_list_get(args[0], i - 1);
        spl_list_push(out, item);
        spl_val_release(item);
    }
    return out;
}

static SplValue std_list_contains(SplVM *vm, int argc, SplValue *args) {
    if (argc < 2 || args[0].type != VAL_LIST) {
        spl_vm_set_error(vm, "list.contains(lst, val) expects a list and a value");
        return spl_val_bool(false);
    }
    size_t n = spl_list_len(args[0]);
    for (size_t i = 0; i < n; i++) {
        SplValue item = spl_list_get(args[0], i);
        bool eq = spl_val_equals(item, args[1]);
        spl_val_release(item);
        if (eq) return spl_val_bool(true);
    }
    return spl_val_bool(false);
}

/* ---------------- sys ---------------- */

static SplValue std_sys_args(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    (void)argc;
    (void)args;
    SplValue list = spl_val_list();
    for (int i = 0; i < g_argc; i++) {
        SplValue s = spl_val_cstr(g_argv[i]);
        spl_list_push(list, s);
        spl_val_release(s);
    }
    return list;
}

static SplValue std_sys_env(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "sys.env(name) expects a string");
        return spl_val_null();
    }
    const char *val = getenv(args[0].as.str_val->data);
    return val ? spl_val_cstr(val) : spl_val_null();
}

static SplValue std_sys_exit(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    int code = 0;
    if (argc >= 1 && args[0].type == VAL_INT) {
        code = (int)args[0].as.int_val;
    }
    exit(code);
    return spl_val_null();
}

/* ---------------- Baked-in Libraries (import spl.<lib>) ---------------- */

static void map_set_str(SplValue map, const char *key, const char *val) {
    SplValue v = spl_val_cstr(val);
    spl_map_set(map, key, v);
    spl_val_release(v);
}

static void map_set_num(SplValue map, const char *key, double val) {
    SplValue v = spl_val_float(val);
    spl_map_set(map, key, v);
    spl_val_release(v);
}

/* spl.backgrounds */
static SplValue bg_gradient(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    SplValue m = spl_val_map();
    map_set_str(m, "type", "gradient");
    if (argc >= 1) spl_map_set(m, "from", args[0]);
    if (argc >= 2) spl_map_set(m, "to", args[1]);
    double angle = 180.0;
    if (argc >= 3) as_number(args[2], &angle);
    map_set_num(m, "angle", angle);
    return m;
}

static SplValue bg_solid(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    SplValue m = spl_val_map();
    map_set_str(m, "type", "solid");
    if (argc >= 1) spl_map_set(m, "color", args[0]);
    return m;
}

static SplValue bg_blur(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    SplValue m = spl_val_map();
    map_set_str(m, "type", "blur");
    double r = 8.0;
    if (argc >= 1) as_number(args[0], &r);
    map_set_num(m, "radius", r);
    return m;
}

static SplValue bg_pattern(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    SplValue m = spl_val_map();
    map_set_str(m, "type", "pattern");
    if (argc >= 1) spl_map_set(m, "name", args[0]);
    if (argc >= 2) spl_map_set(m, "color", args[1]);
    return m;
}

/* spl.animations */
static SplValue anim_make(const char *type, int argc, SplValue *args) {
    SplValue m = spl_val_map();
    map_set_str(m, "type", type);
    double dur = 300.0;
    if (argc >= 1) as_number(args[0], &dur);
    map_set_num(m, "duration", dur);
    return m;
}

static SplValue anim_fade_in(SplVM *vm, int argc, SplValue *args) { (void)vm; return anim_make("fade_in", argc, args); }
static SplValue anim_fade_out(SplVM *vm, int argc, SplValue *args) { (void)vm; return anim_make("fade_out", argc, args); }
static SplValue anim_pulse(SplVM *vm, int argc, SplValue *args) { (void)vm; return anim_make("pulse", argc, args); }

static SplValue anim_slide(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    SplValue m = spl_val_map();
    map_set_str(m, "type", "slide");
    if (argc >= 1) spl_map_set(m, "direction", args[0]);
    double dur = 300.0;
    if (argc >= 2) as_number(args[1], &dur);
    map_set_num(m, "duration", dur);
    return m;
}

static SplValue anim_spring(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    SplValue m = spl_val_map();
    map_set_str(m, "type", "spring");
    double stiff = 100.0, damp = 10.0;
    if (argc >= 1) as_number(args[0], &stiff);
    if (argc >= 2) as_number(args[1], &damp);
    map_set_num(m, "stiffness", stiff);
    map_set_num(m, "damping", damp);
    return m;
}

/* spl.icons */
static SplValue icons_get(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "icons.get(name) expects a string");
        return spl_val_null();
    }
    const char *n = args[0].as.str_val->data;
    if (strcmp(n, "home") == 0) return spl_val_cstr("\xF0\x9F\x8F\xA0");
    if (strcmp(n, "search") == 0) return spl_val_cstr("\xF0\x9F\x94\x8D");
    if (strcmp(n, "settings") == 0) return spl_val_cstr("\xE2\x9A\x99");
    if (strcmp(n, "user") == 0) return spl_val_cstr("\xF0\x9F\x91\xA4");
    if (strcmp(n, "heart") == 0) return spl_val_cstr("\xE2\x9D\xA4");
    if (strcmp(n, "star") == 0) return spl_val_cstr("\xE2\xAD\x90");
    if (strcmp(n, "check") == 0) return spl_val_cstr("\xE2\x9C\x94");
    if (strcmp(n, "close") == 0) return spl_val_cstr("\xE2\x9C\x96");
    if (strcmp(n, "plus") == 0) return spl_val_cstr("+");
    if (strcmp(n, "minus") == 0) return spl_val_cstr("-");
    if (strcmp(n, "play") == 0) return spl_val_cstr("\xE2\x96\xB6");
    if (strcmp(n, "pause") == 0) return spl_val_cstr("\xE2\x8F\xB8");
    if (strcmp(n, "folder") == 0) return spl_val_cstr("\xF0\x9F\x93\x81");
    if (strcmp(n, "file") == 0) return spl_val_cstr("\xF0\x9F\x93\x84");
    if (strcmp(n, "trash") == 0) return spl_val_cstr("\xF0\x9F\x97\x91");
    if (strcmp(n, "edit") == 0) return spl_val_cstr("\xE2\x9C\x8F");
    char buf[128];
    snprintf(buf, sizeof(buf), "[icon:%s]", n);
    return spl_val_cstr(buf);
}

static SplValue icons_list(SplVM *vm, int argc, SplValue *args) {
    (void)vm; (void)argc; (void)args;
    static const char *names[] = {
        "home", "search", "settings", "user", "heart", "star", "check", "close",
        "plus", "minus", "play", "pause", "folder", "file", "trash", "edit"
    };
    SplValue lst = spl_val_list();
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        SplValue s = spl_val_cstr(names[i]);
        spl_list_push(lst, s);
        spl_val_release(s);
    }
    return lst;
}

/* spl.audio */
static double g_audio_volume = 1.0;

static SplValue audio_play(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "audio.play(path) expects a string");
        return spl_val_bool(false);
    }
    return spl_val_bool(args[0].as.str_val->len > 0);
}

static SplValue audio_stop(SplVM *vm, int argc, SplValue *args) {
    (void)vm; (void)argc; (void)args;
    return spl_val_null();
}

static SplValue audio_volume(SplVM *vm, int argc, SplValue *args) {
    double v = g_audio_volume;
    if (argc >= 1) {
        if (!as_number(args[0], &v)) {
            spl_vm_set_error(vm, "audio.volume(level) expects a number");
            return spl_val_float(g_audio_volume);
        }
        if (v < 0.0) v = 0.0;
        if (v > 1.0) v = 1.0;
        g_audio_volume = v;
    }
    return spl_val_float(g_audio_volume);
}

static SplValue audio_beep(SplVM *vm, int argc, SplValue *args) {
    (void)vm; (void)argc; (void)args;
    putchar('\a');
    fflush(stdout);
    return spl_val_null();
}

/* spl.net */
static SplValue net_get(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "net.get(url) expects a string");
        return spl_val_null();
    }
    SplValue m = spl_val_map();
    SplValue st = spl_val_int(200);
    spl_map_set(m, "status", st);
    spl_val_release(st);
    spl_map_set(m, "url", args[0]);
    map_set_str(m, "body", "");
    return m;
}

static SplValue net_post(SplVM *vm, int argc, SplValue *args) {
    if (argc < 2 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "net.post(url, body) expects a url string");
        return spl_val_null();
    }
    SplValue m = spl_val_map();
    SplValue st = spl_val_int(200);
    spl_map_set(m, "status", st);
    spl_val_release(st);
    spl_map_set(m, "url", args[0]);
    spl_map_set(m, "body", args[1]);
    return m;
}

static SplValue net_url_encode(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "net.url_encode(s) expects a string");
        return spl_val_null();
    }
    const char *s = args[0].as.str_val->data;
    size_t slen = args[0].as.str_val->len;
    char *buf = malloc(slen * 3 + 1);
    size_t pos = 0;
    static const char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < slen; i++) {
        unsigned char c = (unsigned char)s[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            buf[pos++] = (char)c;
        } else {
            buf[pos++] = '%';
            buf[pos++] = hex[(c >> 4) & 0xF];
            buf[pos++] = hex[c & 0xF];
        }
    }
    buf[pos] = '\0';
    SplValue res = spl_val_string(buf, pos);
    free(buf);
    return res;
}

/* spl.storage */
static SplValue g_storage_map = { .type = VAL_NULL };

static void ensure_storage_map(void) {
    if (g_storage_map.type != VAL_MAP) {
        g_storage_map = spl_val_map();
    }
}

static SplValue storage_set(SplVM *vm, int argc, SplValue *args) {
    if (argc < 2 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "storage.set(key, val) expects a key string");
        return spl_val_null();
    }
    ensure_storage_map();
    spl_map_set(g_storage_map, args[0].as.str_val->data, args[1]);
    return spl_val_retain(args[1]);
}

static SplValue storage_get(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "storage.get(key, [default]) expects a key string");
        return spl_val_null();
    }
    ensure_storage_map();
    bool found = false;
    SplValue v = spl_map_get(g_storage_map, args[0].as.str_val->data, &found);
    if (found) return v;
    return (argc >= 2) ? spl_val_retain(args[1]) : spl_val_null();
}

static SplValue storage_has(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "storage.has(key) expects a key string");
        return spl_val_bool(false);
    }
    ensure_storage_map();
    return spl_val_bool(spl_map_has(g_storage_map, args[0].as.str_val->data));
}

static SplValue storage_clear(SplVM *vm, int argc, SplValue *args) {
    (void)vm; (void)argc; (void)args;
    if (g_storage_map.type == VAL_MAP) {
        spl_val_release(g_storage_map);
        g_storage_map = spl_val_null();
    }
    return spl_val_null();
}

/* spl.crypto */
static SplValue crypto_hash(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "crypto.hash(s) expects a string");
        return spl_val_null();
    }
    const unsigned char *s = (const unsigned char *)args[0].as.str_val->data;
    size_t len = args[0].as.str_val->len;
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= s[i];
        h *= 1099511628211ULL;
    }
    char buf[17];
    snprintf(buf, sizeof(buf), "%016llx", (unsigned long long)h);
    return spl_val_string(buf, 16);
}

static SplValue crypto_uuid(SplVM *vm, int argc, SplValue *args) {
    (void)vm; (void)argc; (void)args;
    char buf[37];
    snprintf(buf, sizeof(buf), "%08x-%04x-4%03x-%04x-%012llx",
             (unsigned int)(rand() & 0xFFFFFFFF),
             (unsigned int)(rand() & 0xFFFF),
             (unsigned int)(rand() & 0xFFF),
             (unsigned int)((rand() & 0x3FFF) | 0x8000),
             (unsigned long long)(((uint64_t)rand() << 16) ^ (uint64_t)rand()) & 0xFFFFFFFFFFFFULL);
    return spl_val_string(buf, 36);
}

static SplValue crypto_base64_encode(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "crypto.base64_encode(s) expects a string");
        return spl_val_null();
    }
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *in = (const unsigned char *)args[0].as.str_val->data;
    size_t len = args[0].as.str_val->len;
    size_t out_len = 4 * ((len + 2) / 3);
    char *out = malloc(out_len + 1);
    size_t j = 0;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t a = in[i];
        uint32_t b = (i + 1 < len) ? in[i + 1] : 0;
        uint32_t c = (i + 2 < len) ? in[i + 2] : 0;
        uint32_t triple = (a << 16) | (b << 8) | c;
        out[j++] = tbl[(triple >> 18) & 0x3F];
        out[j++] = tbl[(triple >> 12) & 0x3F];
        out[j++] = (i + 1 < len) ? tbl[(triple >> 6) & 0x3F] : '=';
        out[j++] = (i + 2 < len) ? tbl[triple & 0x3F] : '=';
    }
    out[j] = '\0';
    SplValue res = spl_val_string(out, j);
    free(out);
    return res;
}

/* spl.charts */
static SplValue chart_make(const char *type, int argc, SplValue *args) {
    SplValue m = spl_val_map();
    map_set_str(m, "type", type);
    if (argc >= 1) spl_map_set(m, "data", args[0]);
    if (argc >= 2) spl_map_set(m, "title", args[1]);
    return m;
}

static SplValue charts_bar(SplVM *vm, int argc, SplValue *args) { (void)vm; return chart_make("bar", argc, args); }
static SplValue charts_line(SplVM *vm, int argc, SplValue *args) { (void)vm; return chart_make("line", argc, args); }
static SplValue charts_pie(SplVM *vm, int argc, SplValue *args) { (void)vm; return chart_make("pie", argc, args); }

/* spl.colors */
static SplValue colors_hex(SplVM *vm, int argc, SplValue *args) {
    if (argc < 1 || args[0].type != VAL_STRING) {
        spl_vm_set_error(vm, "colors.hex(str) expects a string");
        return spl_val_null();
    }
    SplValue m = spl_val_map();
    map_set_str(m, "type", "hex");
    spl_map_set(m, "value", args[0]);
    return m;
}

static SplValue colors_rgb(SplVM *vm, int argc, SplValue *args) {
    double r = 0, g = 0, b = 0;
    if (argc < 3 || !as_number(args[0], &r) || !as_number(args[1], &g) || !as_number(args[2], &b)) {
        spl_vm_set_error(vm, "colors.rgb(r, g, b) expects three numbers");
        return spl_val_null();
    }
    SplValue m = spl_val_map();
    map_set_str(m, "type", "rgb");
    map_set_num(m, "r", r);
    map_set_num(m, "g", g);
    map_set_num(m, "b", b);
    return m;
}

static SplValue colors_rgba(SplVM *vm, int argc, SplValue *args) {
    double r = 0, g = 0, b = 0, a = 1.0;
    if (argc < 4 || !as_number(args[0], &r) || !as_number(args[1], &g) ||
        !as_number(args[2], &b) || !as_number(args[3], &a)) {
        spl_vm_set_error(vm, "colors.rgba(r, g, b, a) expects four numbers");
        return spl_val_null();
    }
    SplValue m = spl_val_map();
    map_set_str(m, "type", "rgba");
    map_set_num(m, "r", r);
    map_set_num(m, "g", g);
    map_set_num(m, "b", b);
    map_set_num(m, "a", a);
    return m;
}

static SplValue colors_hsl(SplVM *vm, int argc, SplValue *args) {
    double h = 0, s = 0, l = 0;
    if (argc < 3 || !as_number(args[0], &h) || !as_number(args[1], &s) || !as_number(args[2], &l)) {
        spl_vm_set_error(vm, "colors.hsl(h, s, l) expects three numbers");
        return spl_val_null();
    }
    SplValue m = spl_val_map();
    map_set_str(m, "type", "hsl");
    map_set_num(m, "h", h);
    map_set_num(m, "s", s);
    map_set_num(m, "l", l);
    return m;
}

static SplValue colors_mix(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    SplValue m = spl_val_map();
    map_set_str(m, "type", "mix");
    if (argc >= 1) spl_map_set(m, "a", args[0]);
    if (argc >= 2) spl_map_set(m, "b", args[1]);
    double t = 0.5;
    if (argc >= 3) as_number(args[2], &t);
    map_set_num(m, "t", t);
    return m;
}

static SplValue colors_lighten(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    SplValue m = spl_val_map();
    map_set_str(m, "type", "lighten");
    if (argc >= 1) spl_map_set(m, "color", args[0]);
    double amt = 0.1;
    if (argc >= 2) as_number(args[1], &amt);
    map_set_num(m, "amount", amt);
    return m;
}

static SplValue colors_darken(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    SplValue m = spl_val_map();
    map_set_str(m, "type", "darken");
    if (argc >= 1) spl_map_set(m, "color", args[0]);
    double amt = 0.1;
    if (argc >= 2) as_number(args[1], &amt);
    map_set_num(m, "amount", amt);
    return m;
}

int spl_stdlib_import(SplVM *vm, const char *lib_name) {
    if (!vm || !lib_name) return -1;
    const char *name = lib_name;
    if (strncmp(name, "spl.", 4) == 0) {
        name += 4;
    }
    if (strcmp(name, "backgrounds") == 0) {
        spl_vm_register_method(vm, "backgrounds", "gradient", bg_gradient);
        spl_vm_register_method(vm, "backgrounds", "solid", bg_solid);
        spl_vm_register_method(vm, "backgrounds", "blur", bg_blur);
        spl_vm_register_method(vm, "backgrounds", "pattern", bg_pattern);
        return 0;
    }
    if (strcmp(name, "animations") == 0) {
        spl_vm_register_method(vm, "animations", "fade_in", anim_fade_in);
        spl_vm_register_method(vm, "animations", "fade_out", anim_fade_out);
        spl_vm_register_method(vm, "animations", "slide", anim_slide);
        spl_vm_register_method(vm, "animations", "spring", anim_spring);
        spl_vm_register_method(vm, "animations", "pulse", anim_pulse);
        return 0;
    }
    if (strcmp(name, "icons") == 0) {
        spl_vm_register_method(vm, "icons", "get", icons_get);
        spl_vm_register_method(vm, "icons", "list", icons_list);
        return 0;
    }
    if (strcmp(name, "audio") == 0) {
        spl_vm_register_method(vm, "audio", "play", audio_play);
        spl_vm_register_method(vm, "audio", "stop", audio_stop);
        spl_vm_register_method(vm, "audio", "volume", audio_volume);
        spl_vm_register_method(vm, "audio", "beep", audio_beep);
        return 0;
    }
    if (strcmp(name, "net") == 0) {
        spl_vm_register_method(vm, "net", "get", net_get);
        spl_vm_register_method(vm, "net", "post", net_post);
        spl_vm_register_method(vm, "net", "url_encode", net_url_encode);
        return 0;
    }
    if (strcmp(name, "storage") == 0) {
        spl_vm_register_method(vm, "storage", "set", storage_set);
        spl_vm_register_method(vm, "storage", "get", storage_get);
        spl_vm_register_method(vm, "storage", "has", storage_has);
        spl_vm_register_method(vm, "storage", "clear", storage_clear);
        return 0;
    }
    if (strcmp(name, "crypto") == 0) {
        spl_vm_register_method(vm, "crypto", "hash", crypto_hash);
        spl_vm_register_method(vm, "crypto", "uuid", crypto_uuid);
        spl_vm_register_method(vm, "crypto", "base64_encode", crypto_base64_encode);
        return 0;
    }
    if (strcmp(name, "charts") == 0) {
        spl_vm_register_method(vm, "charts", "bar", charts_bar);
        spl_vm_register_method(vm, "charts", "line", charts_line);
        spl_vm_register_method(vm, "charts", "pie", charts_pie);
        return 0;
    }
    if (strcmp(name, "colors") == 0) {
        spl_vm_register_method(vm, "colors", "hex", colors_hex);
        spl_vm_register_method(vm, "colors", "rgb", colors_rgb);
        spl_vm_register_method(vm, "colors", "rgba", colors_rgba);
        spl_vm_register_method(vm, "colors", "hsl", colors_hsl);
        spl_vm_register_method(vm, "colors", "mix", colors_mix);
        spl_vm_register_method(vm, "colors", "lighten", colors_lighten);
        spl_vm_register_method(vm, "colors", "darken", colors_darken);
        return 0;
    }
    return -1;
}

/* ---------------- Registration ---------------- */

void spl_stdlib_register(SplVM *vm) {
    if (!vm) return;

    /* Globals */
    spl_vm_register_native(vm, "print", std_print);
    spl_vm_register_native(vm, "println", std_println);

    /* math */
    spl_vm_register_method(vm, "math", "sin", std_math_sin);
    spl_vm_register_method(vm, "math", "cos", std_math_cos);
    spl_vm_register_method(vm, "math", "tan", std_math_tan);
    spl_vm_register_method(vm, "math", "asin", std_math_asin);
    spl_vm_register_method(vm, "math", "acos", std_math_acos);
    spl_vm_register_method(vm, "math", "atan", std_math_atan);
    spl_vm_register_method(vm, "math", "atan2", std_math_atan2);
    spl_vm_register_method(vm, "math", "sqrt", std_math_sqrt);
    spl_vm_register_method(vm, "math", "pow", std_math_pow);
    spl_vm_register_method(vm, "math", "exp", std_math_exp);
    spl_vm_register_method(vm, "math", "log", std_math_log);
    spl_vm_register_method(vm, "math", "log10", std_math_log10);
    spl_vm_register_method(vm, "math", "abs", std_math_abs);
    spl_vm_register_method(vm, "math", "floor", std_math_floor);
    spl_vm_register_method(vm, "math", "ceil", std_math_ceil);
    spl_vm_register_method(vm, "math", "round", std_math_round);
    spl_vm_register_method(vm, "math", "min", std_math_min);
    spl_vm_register_method(vm, "math", "max", std_math_max);
    spl_vm_register_method(vm, "math", "clamp", std_math_clamp);
    spl_vm_register_method(vm, "math", "rand", std_math_rand);
    spl_vm_register_method(vm, "math", "randint", std_math_randint);
    spl_vm_register_method(vm, "math", "seed", std_math_seed);

    bool found = false;
    SplValue math_mod = spl_vm_get_global(vm, "math", &found);
    if (found && math_mod.type == VAL_MAP) {
        SplValue pi = spl_val_float(M_PI);
        SplValue e = spl_val_float(M_E);
        spl_map_set(math_mod, "PI", pi);
        spl_map_set(math_mod, "E", e);
        spl_val_release(pi);
        spl_val_release(e);
        spl_val_release(math_mod);
    }

    /* time */
    spl_vm_register_method(vm, "time", "now", std_time_now);
    spl_vm_register_method(vm, "time", "now_ms", std_time_now_ms);
    spl_vm_register_method(vm, "time", "sleep", std_time_sleep);
    spl_vm_register_method(vm, "time", "format", std_time_format);

    /* fs */
    spl_vm_register_method(vm, "fs", "exists", std_fs_exists);
    spl_vm_register_method(vm, "fs", "read", std_fs_read);
    spl_vm_register_method(vm, "fs", "write", std_fs_write);
    spl_vm_register_method(vm, "fs", "append", std_fs_append);
    spl_vm_register_method(vm, "fs", "remove", std_fs_remove);

    /* str */
    spl_vm_register_method(vm, "str", "len", std_str_len);
    spl_vm_register_method(vm, "str", "upper", std_str_upper);
    spl_vm_register_method(vm, "str", "lower", std_str_lower);
    spl_vm_register_method(vm, "str", "trim", std_str_trim);
    spl_vm_register_method(vm, "str", "split", std_str_split);
    spl_vm_register_method(vm, "str", "join", std_str_join);
    spl_vm_register_method(vm, "str", "contains", std_str_contains);
    spl_vm_register_method(vm, "str", "starts_with", std_str_starts_with);
    spl_vm_register_method(vm, "str", "ends_with", std_str_ends_with);
    spl_vm_register_method(vm, "str", "replace", std_str_replace);
    spl_vm_register_method(vm, "str", "substr", std_str_substr);

    /* list */
    spl_vm_register_method(vm, "list", "len", std_list_len);
    spl_vm_register_method(vm, "list", "push", std_list_push);
    spl_vm_register_method(vm, "list", "pop", std_list_pop);
    spl_vm_register_method(vm, "list", "map", std_list_map);
    spl_vm_register_method(vm, "list", "filter", std_list_filter);
    spl_vm_register_method(vm, "list", "reverse", std_list_reverse);
    spl_vm_register_method(vm, "list", "contains", std_list_contains);

    /* sys */
    spl_vm_register_method(vm, "sys", "args", std_sys_args);
    spl_vm_register_method(vm, "sys", "env", std_sys_env);
    spl_vm_register_method(vm, "sys", "exit", std_sys_exit);
}
