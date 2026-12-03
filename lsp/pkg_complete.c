#include "lsp.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *label;
    const char *insert_text;
    int kind;
    const char *detail;
    const char *doc;
} PkgSymbol;

static const PkgSymbol SPL_ALIASES[] = {
    {"Window", "Window(", 3, "spl.Window(title: string, width: number, height: number)", "Alias for df.Window. Create a top-level application window."},
    {"Button", "Button(", 3, "spl.Button(label: string, on_click: fn)", "Alias for df.Button. Create a clickable button widget."},
    {"Label", "Label(", 3, "spl.Label(text: string)", "Alias for df.Label. Create a text label widget."},
    {"Input", "Input(", 3, "spl.Input(placeholder: string, on_change: fn)", "Alias for df.Input. Create a text input field."},
    {"Box", "Box(", 3, "spl.Box(children: list)", "Alias for df.Box. Create a generic container widget."},
    {"Row", "Row(", 3, "spl.Row(children: list)", "Alias for df.Row. Arrange child widgets horizontally."},
    {"Col", "Col(", 3, "spl.Col(children: list)", "Alias for df.Col. Arrange child widgets vertically."},
    {"pos", "pos(", 3, "spl.pos(x: number, y: number) -> Pos", "Placement helper returning a 2D position (x, y) for UI widgets."},
    {"backgrounds", "backgrounds", 9, "spl.backgrounds (baked-in library)", "Baked-in backgrounds library. Use via `import spl.backgrounds to (pkg, file)`."},
    {"animations", "animations", 9, "spl.animations (baked-in library)", "Baked-in animations library. Use via `import spl.animations to (pkg, file)`."},
    {"icons", "icons", 9, "spl.icons (baked-in library)", "Baked-in icons library. Use via `import spl.icons to (pkg, file)`."},
    {"audio", "audio", 9, "spl.audio (baked-in library)", "Baked-in audio library. Use via `import spl.audio to (pkg, file)`."},
    {"net", "net", 9, "spl.net (baked-in library)", "Baked-in networking library. Use via `import spl.net to (pkg, file)`."},
    {"storage", "storage", 9, "spl.storage (baked-in library)", "Baked-in storage library. Use via `import spl.storage to (pkg, file)`."},
    {"crypto", "crypto", 9, "spl.crypto (baked-in library)", "Baked-in cryptography library. Use via `import spl.crypto to (pkg, file)`."},
    {"charts", "charts", 9, "spl.charts (baked-in library)", "Baked-in charts library. Use via `import spl.charts to (pkg, file)`."},
    {"colors", "colors", 9, "spl.colors (baked-in library)", "Baked-in colors library (hex, rgb, rgba, hsl, mix, lighten, darken)."}
};

static const PkgSymbol POS_SYMBOL = {
    "pos",
    "pos(",
    3,
    "pos(x: number, y: number) -> Pos",
    "Placement helper returning a 2D position (x, y) for UI widgets."
};

static int is_ident_char(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

/* Extract the dotted prefix ending at `offset` (excluding the trailing partial identifier).
   For example, "spl.ui.b" at end -> prefix "spl.ui.".
   Returns length of prefix written to `out`, or 0 if no dot prefix. */
static size_t extract_dot_prefix(const char *text, size_t offset, char *out, size_t out_cap) {
    if (!text || offset == 0 || out_cap == 0) return 0;
    size_t start = offset;
    while (start > 0 && is_ident_char(text[start - 1])) {
        start--;
    }
    if (start == 0 || text[start - 1] != '.') {
        return 0;
    }
    size_t prefix_end = start; /* includes the trailing '.' */
    size_t prefix_start = prefix_end;
    while (prefix_start > 0 && (is_ident_char(text[prefix_start - 1]) || text[prefix_start - 1] == '.')) {
        prefix_start--;
    }
    size_t len = prefix_end - prefix_start;
    if (len == 0 || len >= out_cap) return 0;
    memcpy(out, text + prefix_start, len);
    out[len] = '\0';
    return len;
}

/* Scan `text` for occurrences of `<prefix><ident>` and emit unique `<ident>` completions. */
static void emit_matching_dotted_idents(const char *text, const char *prefix,
                                        LspCompletionEmitFn emit, void *ctx,
                                        const char *detail, const char *doc) {
    if (!text || !prefix) return;
    size_t plen = strlen(prefix);
    const char *p = text;

    /* Simple fixed-size deduplication list */
    char seen[64][64];
    size_t seen_count = 0;

    while ((p = strstr(p, prefix)) != NULL) {
        /* Ensure prefix starts at an identifier boundary */
        if (p > text && (is_ident_char(p[-1]) || p[-1] == '.')) {
            p += plen;
            continue;
        }
        const char *id_start = p + plen;
        const char *id_end = id_start;
        while (*id_end && is_ident_char(*id_end)) {
            id_end++;
        }
        size_t id_len = (size_t)(id_end - id_start);
        if (id_len > 0 && id_len < 64) {
            char ident[64];
            memcpy(ident, id_start, id_len);
            ident[id_len] = '\0';

            int dup = 0;
            for (size_t i = 0; i < seen_count; i++) {
                if (strcmp(seen[i], ident) == 0) {
                    dup = 1;
                    break;
                }
            }
            if (!dup && seen_count < 64) {
                memcpy(seen[seen_count], ident, id_len + 1);
                seen_count++;
                emit(ctx, ident, ident, 3, detail, doc);
            }
        }
        p = id_end;
    }
}

int pkg_complete(const char *text, size_t offset, LspCompletionEmitFn emit, void *ctx) {
    if (!emit) return 0;

    char prefix[128];
    size_t plen = extract_dot_prefix(text, offset, prefix, sizeof(prefix));

    if (plen > 0) {
        if (strcmp(prefix, "spl.") == 0) {
            for (size_t i = 0; i < sizeof(SPL_ALIASES) / sizeof(SPL_ALIASES[0]); i++) {
                emit(ctx, SPL_ALIASES[i].label, SPL_ALIASES[i].insert_text,
                     SPL_ALIASES[i].kind, SPL_ALIASES[i].detail, SPL_ALIASES[i].doc);
            }
            emit_matching_dotted_idents(text, "spl.", emit, ctx,
                                        "spl.<file> module", "SPL file namespace.");
            return 1;
        }

        if (strncmp(prefix, "spl.", 4) == 0) {
            /* spl.<file>.<tag> */
            emit_matching_dotted_idents(text, prefix, emit, ctx,
                                        "spl.<file>.<tag>", "SPL file tag symbol.");
            return 1;
        }

        if (strcmp(prefix, "splv.") == 0 || strcmp(prefix, "spls.") == 0 || strcmp(prefix, "splc.") == 0) {
            const char *kind_doc = (prefix[3] == 'v') ? "SPL View (.splv) namespace." :
                                   (prefix[3] == 's') ? "SPL Style (.spls) namespace." :
                                                        "SPL Component (.splc) namespace.";
            emit_matching_dotted_idents(text, prefix, emit, ctx, prefix, kind_doc);
            return 1;
        }

        if (strncmp(prefix, "splv.", 5) == 0 || strncmp(prefix, "spls.", 5) == 0 || strncmp(prefix, "splc.", 5) == 0) {
            const char *tag_doc = (prefix[3] == 'v') ? "SPL View (.splv) tag symbol." :
                                  (prefix[3] == 's') ? "SPL Style (.spls) tag symbol." :
                                                       "SPL Component (.splc) tag symbol.";
            emit_matching_dotted_idents(text, prefix, emit, ctx, prefix, tag_doc);
            return 1;
        }

        /* Check for multi-segment package prefix like pack.age. */
        int dot_count = 0;
        for (size_t i = 0; i < plen; i++) {
            if (prefix[i] == '.') dot_count++;
        }
        if (dot_count >= 2) {
            emit_matching_dotted_idents(text, prefix, emit, ctx,
                                        "package member", "Package function or symbol.");
            return 1;
        }

        return 0;
    }

    /* Top-level additions: spl., splv., spls., splc. namespaces and pos(x, y) helper */
    emit(ctx, "spl.", "spl.", 9, "SPL package & UI aliases",
         "SPL namespace for spl.<file>.<tag> and UI aliases (spl.Button, spl.Window).");
    emit(ctx, "splv.", "splv.", 9, "SPL View (.splv) header",
         "SPL View header prefix (`splv.<name>.<tag>`) for declarative UI layouts.");
    emit(ctx, "spls.", "spls.", 9, "SPL Style (.spls) header",
         "SPL Style header prefix (`spls.<name>.<tag>`) for reusable theme/color/font tokens.");
    emit(ctx, "splc.", "splc.", 9, "SPL Component (.splc) header",
         "SPL Component header prefix (`splc.<name>.<tag>`) for reusable custom widgets.");
    emit(ctx, POS_SYMBOL.label, POS_SYMBOL.insert_text, POS_SYMBOL.kind,
         POS_SYMBOL.detail, POS_SYMBOL.doc);
    emit(ctx, "import spl.<lib> to pkg, file", "import spl.${1:lib} to ${2:pkg}, ${3:file}\n{spl.${1:lib} {\nimport}", 15,
         "import spl.<lib> to pkg, file",
         "Import a baked-in SPL library (backgrounds, animations, icons, audio, net, storage, crypto, charts, colors) into a package and file.");
    return 0;
}

int pkg_hover(const char *text, const char *word, const char **detail_out, const char **doc_out) {
    (void)text;
    if (!word || !detail_out || !doc_out) return 0;

    if (strcmp(word, "pos") == 0) {
        *detail_out = POS_SYMBOL.detail;
        *doc_out = POS_SYMBOL.doc;
        return 1;
    }

    if (strncmp(word, "spl.", 4) == 0) {
        const char *sub = word + 4;
        for (size_t i = 0; i < sizeof(SPL_ALIASES) / sizeof(SPL_ALIASES[0]); i++) {
            if (strcmp(sub, SPL_ALIASES[i].label) == 0) {
                *detail_out = SPL_ALIASES[i].detail;
                *doc_out = SPL_ALIASES[i].doc;
                return 1;
            }
        }
        if (strchr(sub, '.') != NULL) {
            *detail_out = word;
            *doc_out = "SPL file tag (`spl.<file>.<tag>`).";
            return 1;
        }
        *detail_out = word;
        *doc_out = "SPL file namespace (`spl.<file>`).";
        return 1;
    }

    if (strncmp(word, "splv.", 5) == 0 || strncmp(word, "spls.", 5) == 0 || strncmp(word, "splc.", 5) == 0) {
        *detail_out = word;
        *doc_out = (word[3] == 'v') ? "SPL View (`splv.<name>.<tag>`)." :
                   (word[3] == 's') ? "SPL Style (`spls.<name>.<tag>`)." :
                                      "SPL Component (`splc.<name>.<tag>`).";
        return 1;
    }

    /* Package name: pack.age.fun (at least two dots) */
    const char *d1 = strchr(word, '.');
    if (d1 && strchr(d1 + 1, '.') != NULL) {
        *detail_out = word;
        *doc_out = "Package symbol (`pack.age.fun`).";
        return 1;
    }

    return 0;
}
