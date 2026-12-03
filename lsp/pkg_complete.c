#include "lsp.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *label;
    const char *insert_text;
    int kind; /* 2=Method, 3=Function, 9=Module, 14=Keyword, 15=Snippet */
    const char *detail;
    const char *doc;
} PkgSymbol;

static const PkgSymbol SPL_ALIASES[] = {
    {"Window", "Window(\"${1:Title}\", ${2:800}, ${3:600})", 15, "spl.Window(title: string, width: number, height: number)", "Alias for df.Window. Create a top-level application window."},
    {"Button", "Button(\"${1:Text}\", -> {\n\t$0\n})", 15, "spl.Button(label: string, on_click: fn)", "Alias for df.Button. Create a clickable button widget."},
    {"Label", "Label(\"${1:Text}\")", 15, "spl.Label(text: string)", "Alias for df.Label. Create a text label widget."},
    {"Input", "Input(\"${1:Placeholder}\")", 15, "spl.Input(placeholder: string, on_change: fn)", "Alias for df.Input. Create a text input field."},
    {"Box", "Box([${1:children}])", 15, "spl.Box(children: list)", "Alias for df.Box. Create a generic container widget."},
    {"Row", "Row([${1:children}])", 15, "spl.Row(children: list)", "Alias for df.Row. Arrange child widgets horizontally."},
    {"Col", "Col([${1:children}])", 15, "spl.Col([${1:children}])", "Alias for df.Col. Arrange child widgets vertically."},
    {"Slider", "Slider(${1:0}, ${2:100}, -> {\n\t$0\n})", 15, "spl.Slider(min: number, max: number, on_change: fn)", "Alias for df.Slider. Create a numeric slider widget."},
    {"Check", "Check(\"${1:Label}\", -> {\n\t$0\n})", 15, "spl.Check(label: string, on_change: fn)", "Alias for df.Check. Create a checkbox widget."},
    {"Canvas", "Canvas(${1:400}, ${2:300})", 15, "spl.Canvas(width: number, height: number)", "Alias for df.Canvas. Create a 2D drawing canvas."},
    {"Alert", "Alert(\"${1:Message}\")", 15, "spl.Alert(message: string)", "Alias for df.Alert. Show an alert dialog."},
    {"Textarea", "Textarea(\"${1:Placeholder}\", ${2:40}, ${3:10})", 15, "spl.Textarea(placeholder: string, w: number, h: number)", "Alias for df.Textarea. Create a multi-line text area."},
    {"Dropdown", "Dropdown([${1:\"Option 1\", \"Option 2\"}], -> {\n\t$0\n})", 15, "spl.Dropdown(options: list, on_change: fn)", "Alias for df.Dropdown. Create a dropdown selector."},
    {"Progress", "Progress(${1:50})", 15, "spl.Progress(value: number)", "Alias for df.Progress. Create a progress bar."},
    {"Tabs", "Tabs([${1:\"Tab 1\", \"Tab 2\"}])", 15, "spl.Tabs(names: list)", "Alias for df.Tabs. Create a tabbed container."},
    {"Modal", "Modal(\"${1:Title}\", \"${2:Body}\")", 15, "spl.Modal(title: string, body: string)", "Alias for df.Modal. Create a modal dialog."},
    {"pos", "pos(${1:x}, ${2:y})", 15, "spl.pos(x: number, y: number) -> Pos", "Placement helper returning a 2D position (x, y) for UI widgets."},
    {"backgrounds", "backgrounds", 9, "spl.backgrounds (baked-in library)", "Baked-in backgrounds library. Use via `import spl.backgrounds to pkg, file`."},
    {"animations", "animations", 9, "spl.animations (baked-in library)", "Baked-in animations library. Use via `import spl.animations to pkg, file`."},
    {"icons", "icons", 9, "spl.icons (baked-in library)", "Baked-in icons library. Use via `import spl.icons to pkg, file`."},
    {"audio", "audio", 9, "spl.audio (baked-in library)", "Baked-in audio library. Use via `import spl.audio to pkg, file`."},
    {"net", "net", 9, "spl.net (baked-in library)", "Baked-in networking library. Use via `import spl.net to pkg, file`."},
    {"storage", "storage", 9, "spl.storage (baked-in library)", "Baked-in storage library. Use via `import spl.storage to pkg, file`."},
    {"crypto", "crypto", 9, "spl.crypto (baked-in library)", "Baked-in cryptography library. Use via `import spl.crypto to pkg, file`."},
    {"charts", "charts", 9, "spl.charts (baked-in library)", "Baked-in charts library. Use via `import spl.charts to pkg, file`."},
    {"colors", "colors", 9, "spl.colors (baked-in library)", "Baked-in colors library (hex, rgb, rgba, hsl, mix, lighten, darken)."}
};

static const PkgSymbol LANG_SNIPPETS[] = {
    {"package", "package=(\"${1:pack.age.app}\")", 15, "package=(\"pack.age.app\")", "Declare the package name for this SPL file."},
    {"df", "df ${1:name}(${2:params}) {\n\t$0\n}", 15, "df name(params) { ... }", "Define a function in SPL."},
    {"if", "if (${1:cond}) {\n\t$0\n}", 15, "if (cond) { ... }", "Conditional branch."},
    {"for", "for (${1:item} in ${2:list}) {\n\t$0\n}", 15, "for (item in list) { ... }", "Iterate over a list or range."},
    {"while", "while (${1:cond}) {\n\t$0\n}", 15, "while (cond) { ... }", "While loop."},
    {"##(", "##( ${1:comment} )", 15, "##( comment )", "SPL block/inline comment."},
    {"{{", "{{\n\t$0\n}}", 15, "{{ ... }}", "Double-brace scoped block."},
    {"[[", "[[ ${1:condition} ]]", 15, "[[ condition ]]", "Double-bracket guard/assert statement."},
    {"win.theme", "win.theme(\"${1|dark,light|}\")", 15, "win.theme(\"dark\"|\"light\")", "Set the window theme."},
    {"win.pos", "win.pos(${1:x}, ${2:y})", 15, "win.pos(x, y)", "Set the window or widget position."},
    {"->", "-> {\n\t$0\n}", 15, "-> { ... }", "Anonymous lambda / callback block."},
    {"pos", "pos(${1:x}, ${2:y})", 15, "pos(x: number, y: number) -> Pos", "Placement helper returning a 2D position (x, y) for UI widgets."}
};

static const PkgSymbol GUI_SNIPPETS[] = {
    {"df.Window", "df.Window(\"${1:Title}\", ${2:800}, ${3:600})", 15, "df.Window(title, width, height)", "Create a top-level application window."},
    {"df.Button", "df.Button(\"${1:Text}\", -> {\n\t$0\n})", 15, "df.Button(text, on_click)", "Create a clickable button widget."},
    {"df.Label", "df.Label(\"${1:Text}\")", 15, "df.Label(text)", "Create a text label widget."},
    {"df.Input", "df.Input(\"${1:Placeholder}\")", 15, "df.Input(placeholder)", "Create a text input field."},
    {"df.Slider", "df.Slider(${1:0}, ${2:100}, -> {\n\t$0\n})", 15, "df.Slider(min, max, on_change)", "Create a numeric slider widget."},
    {"df.Check", "df.Check(\"${1:Label}\", -> {\n\t$0\n})", 15, "df.Check(label, on_change)", "Create a checkbox widget."},
    {"df.Canvas", "df.Canvas(${1:400}, ${2:300})", 15, "df.Canvas(width, height)", "Create a 2D drawing canvas."},
    {"df.Alert", "df.Alert(\"${1:Message}\")", 15, "df.Alert(message)", "Show an alert dialog."},
    {"df.Textarea", "df.Textarea(\"${1:Placeholder}\", ${2:40}, ${3:10})", 15, "df.Textarea(placeholder, w, h)", "Create a multi-line text area."},
    {"df.Dropdown", "df.Dropdown([${1:\"Option 1\", \"Option 2\"}], -> {\n\t$0\n})", 15, "df.Dropdown(options, on_change)", "Create a dropdown selector."},
    {"df.Progress", "df.Progress(${1:50})", 15, "df.Progress(value)", "Create a progress bar."},
    {"df.Tabs", "df.Tabs([${1:\"Tab 1\", \"Tab 2\"}])", 15, "df.Tabs(names)", "Create a tabbed container."},
    {"df.Modal", "df.Modal(\"${1:Title}\", \"${2:Body}\")", 15, "df.Modal(title, body)", "Create a modal dialog."},
    {".bg", ".bg(\"${1:#1a1a2e}\")", 15, "widget.bg(color)", "Set widget background color."},
    {".fg", ".fg(\"${1:#ffffff}\")", 15, "widget.fg(color)", "Set widget foreground/text color."},
    {".size", ".size(${1:w}, ${2:h})", 15, "widget.size(w, h)", "Set widget width and height."},
    {".font", ".font(\"${1:Sans}\", ${2:14})", 15, "widget.font(name, size)", "Set widget font family and size."}
};

static const PkgSymbol IMPORT_SNIPPETS[] = {
    {"import spl.backgrounds", "import spl.backgrounds to ${1:pack.age.fun}, ${2:main.spl}\n{spl.backgrounds {\nimport}", 15, "import spl.backgrounds", "Import baked-in backgrounds library."},
    {"import spl.animations", "import spl.animations to ${1:pack.age.fun}, ${2:main.spl}\n{spl.animations {\nimport}", 15, "import spl.animations", "Import baked-in animations library."},
    {"import spl.icons", "import spl.icons to ${1:pack.age.fun}, ${2:main.spl}\n{spl.icons {\nimport}", 15, "import spl.icons", "Import baked-in icons library."},
    {"import spl.audio", "import spl.audio to ${1:pack.age.fun}, ${2:main.spl}\n{spl.audio {\nimport}", 15, "import spl.audio", "Import baked-in audio library."},
    {"import spl.net", "import spl.net to ${1:pack.age.fun}, ${2:main.spl}\n{spl.net {\nimport}", 15, "import spl.net", "Import baked-in networking library."},
    {"import spl.storage", "import spl.storage to ${1:pack.age.fun}, ${2:main.spl}\n{spl.storage {\nimport}", 15, "import spl.storage", "Import baked-in storage library."},
    {"import spl.crypto", "import spl.crypto to ${1:pack.age.fun}, ${2:main.spl}\n{spl.crypto {\nimport}", 15, "import spl.crypto", "Import baked-in cryptography library."},
    {"import spl.charts", "import spl.charts to ${1:pack.age.fun}, ${2:main.spl}\n{spl.charts {\nimport}", 15, "import spl.charts", "Import baked-in charts library."},
    {"import spl.colors", "import spl.colors to ${1:pack.age.fun}, ${2:main.spl}\n{spl.colors {\nimport}", 15, "import spl.colors", "Import baked-in colors library."}
};

static const PkgSymbol LIB_BACKGROUNDS[] = {
    {"gradient", "gradient(\"${1:#1a1a2e}\", \"${2:#16213e}\", ${3:45})", 15, "backgrounds.gradient(c1, c2, angle)", "Create a linear gradient background."},
    {"solid", "solid(\"${1:#1a1a2e}\")", 15, "backgrounds.solid(color)", "Create a solid color background."},
    {"blur", "blur(${1:10})", 15, "backgrounds.blur(radius)", "Create a blurred background effect."},
    {"pattern", "pattern(\"${1:dots}\", \"${2:#ffffff}\")", 15, "backgrounds.pattern(name, color)", "Create a repeating pattern background."}
};

static const PkgSymbol LIB_ANIMATIONS[] = {
    {"fade_in", "fade_in(${1:widget}, ${2:300})", 15, "animations.fade_in(widget, ms)", "Fade in a widget over ms milliseconds."},
    {"fade_out", "fade_out(${1:widget}, ${2:300})", 15, "animations.fade_out(widget, ms)", "Fade out a widget over ms milliseconds."},
    {"slide", "slide(${1:widget}, ${2:0}, ${3:0}, ${4:300})", 15, "animations.slide(widget, dx, dy, ms)", "Slide a widget by (dx, dy) over ms."},
    {"spring", "spring(${1:widget}, ${2:1.0}, ${3:0.5})", 15, "animations.spring(widget, stiffness, damping)", "Apply spring physics animation."},
    {"pulse", "pulse(${1:widget}, ${2:1000})", 15, "animations.pulse(widget, ms)", "Pulse a widget's opacity/scale."}
};

static const PkgSymbol LIB_ICONS[] = {
    {"get", "get(\"${1:home}\")", 15, "icons.get(name)", "Get a built-in icon by name."},
    {"list", "list()", 15, "icons.list()", "List all available built-in icon names."}
};

static const PkgSymbol LIB_AUDIO[] = {
    {"play", "play(\"${1:sound.wav}\")", 15, "audio.play(path)", "Play an audio file."},
    {"stop", "stop()", 15, "audio.stop()", "Stop currently playing audio."},
    {"volume", "volume(${1:0.8})", 15, "audio.volume(level)", "Set audio volume (0.0 to 1.0)."},
    {"beep", "beep(${1:440}, ${2:200})", 15, "audio.beep(freq, ms)", "Play a synthesized tone."}
};

static const PkgSymbol LIB_NET[] = {
    {"get", "get(\"${1:https://example.com}\")", 15, "net.get(url)", "Perform an HTTP GET request."},
    {"post", "post(\"${1:https://example.com}\", ${2:body})", 15, "net.post(url, body)", "Perform an HTTP POST request."},
    {"url_encode", "url_encode(\"${1:text}\")", 15, "net.url_encode(str)", "URL-encode a string."}
};

static const PkgSymbol LIB_STORAGE[] = {
    {"set", "set(\"${1:key}\", ${2:val})", 15, "storage.set(key, value)", "Store a key-value pair."},
    {"get", "get(\"${1:key}\")", 15, "storage.get(key)", "Retrieve a value by key."},
    {"has", "has(\"${1:key}\")", 15, "storage.has(key)", "Check if a key exists in storage."},
    {"clear", "clear()", 15, "storage.clear()", "Clear all stored keys."}
};

static const PkgSymbol LIB_CRYPTO[] = {
    {"hash", "hash(\"${1:data}\")", 15, "crypto.hash(data)", "Compute a cryptographic hash."},
    {"uuid", "uuid()", 15, "crypto.uuid()", "Generate a random UUID v4 string."},
    {"base64_encode", "base64_encode(\"${1:data}\")", 15, "crypto.base64_encode(data)", "Encode data as Base64."}
};

static const PkgSymbol LIB_CHARTS[] = {
    {"bar", "bar(${1:data})", 15, "charts.bar(data)", "Create a bar chart."},
    {"line", "line(${1:data})", 15, "charts.line(data)", "Create a line chart."},
    {"pie", "pie(${1:data})", 15, "charts.pie(data)", "Create a pie chart."}
};

static const PkgSymbol LIB_COLORS[] = {
    {"hex", "hex(\"${1:#ff00aa}\")", 15, "colors.hex(hex_str)", "Parse a hex color string."},
    {"rgb", "rgb(${1:255}, ${2:0}, ${3:170})", 15, "colors.rgb(r, g, b)", "Create an RGB color."},
    {"rgba", "rgba(${1:255}, ${2:0}, ${3:170}, ${4:1.0})", 15, "colors.rgba(r, g, b, a)", "Create an RGBA color."},
    {"hsl", "hsl(${1:320}, ${2:100}, ${3:50})", 15, "colors.hsl(h, s, l)", "Create an HSL color."},
    {"mix", "mix(${1:c1}, ${2:c2}, ${3:0.5})", 15, "colors.mix(c1, c2, t)", "Mix two colors by factor t."},
    {"lighten", "lighten(${1:c}, ${2:0.2})", 15, "colors.lighten(color, amount)", "Lighten a color."},
    {"darken", "darken(${1:c}, ${2:0.2})", 15, "colors.darken(color, amount)", "Darken a color."}
};

static void emit_pkg_list(LspCompletionEmitFn emit, void *ctx, const PkgSymbol *syms, size_t count) {
    for (size_t i = 0; i < count; i++) {
        emit(ctx, syms[i].label, syms[i].insert_text, syms[i].kind, syms[i].detail, syms[i].doc);
    }
}

#include "pkg_complete_tables.h"

void spl_lsp_get_expanded_completions(LspCompletionEmitFn emit, void *ctx) {
    if (!emit) return;
    emit_pkg_list(emit, ctx, EXPANDED_COMPLETIONS,
                  sizeof(EXPANDED_COMPLETIONS) / sizeof(EXPANDED_COMPLETIONS[0]));
}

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

    char seen[64][64];
    size_t seen_count = 0;

    while ((p = strstr(p, prefix)) != NULL) {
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
            emit_pkg_list(emit, ctx, SPL_ALIASES, sizeof(SPL_ALIASES) / sizeof(SPL_ALIASES[0]));
            emit_matching_dotted_idents(text, "spl.", emit, ctx,
                                        "spl.<file> module", "SPL file namespace.");
            return 1;
        }
        if (strcmp(prefix, "backgrounds.") == 0 || strcmp(prefix, "spl.backgrounds.") == 0) {
            emit_pkg_list(emit, ctx, LIB_BACKGROUNDS, sizeof(LIB_BACKGROUNDS) / sizeof(LIB_BACKGROUNDS[0]));
            return 1;
        }
        if (strcmp(prefix, "animations.") == 0 || strcmp(prefix, "spl.animations.") == 0) {
            emit_pkg_list(emit, ctx, LIB_ANIMATIONS, sizeof(LIB_ANIMATIONS) / sizeof(LIB_ANIMATIONS[0]));
            return 1;
        }
        if (strcmp(prefix, "icons.") == 0 || strcmp(prefix, "spl.icons.") == 0) {
            emit_pkg_list(emit, ctx, LIB_ICONS, sizeof(LIB_ICONS) / sizeof(LIB_ICONS[0]));
            return 1;
        }
        if (strcmp(prefix, "audio.") == 0 || strcmp(prefix, "spl.audio.") == 0) {
            emit_pkg_list(emit, ctx, LIB_AUDIO, sizeof(LIB_AUDIO) / sizeof(LIB_AUDIO[0]));
            return 1;
        }
        if (strcmp(prefix, "net.") == 0 || strcmp(prefix, "spl.net.") == 0) {
            emit_pkg_list(emit, ctx, LIB_NET, sizeof(LIB_NET) / sizeof(LIB_NET[0]));
            return 1;
        }
        if (strcmp(prefix, "storage.") == 0 || strcmp(prefix, "spl.storage.") == 0) {
            emit_pkg_list(emit, ctx, LIB_STORAGE, sizeof(LIB_STORAGE) / sizeof(LIB_STORAGE[0]));
            return 1;
        }
        if (strcmp(prefix, "crypto.") == 0 || strcmp(prefix, "spl.crypto.") == 0) {
            emit_pkg_list(emit, ctx, LIB_CRYPTO, sizeof(LIB_CRYPTO) / sizeof(LIB_CRYPTO[0]));
            return 1;
        }
        if (strcmp(prefix, "charts.") == 0 || strcmp(prefix, "spl.charts.") == 0) {
            emit_pkg_list(emit, ctx, LIB_CHARTS, sizeof(LIB_CHARTS) / sizeof(LIB_CHARTS[0]));
            return 1;
        }
        if (strcmp(prefix, "colors.") == 0 || strcmp(prefix, "spl.colors.") == 0) {
            emit_pkg_list(emit, ctx, LIB_COLORS, sizeof(LIB_COLORS) / sizeof(LIB_COLORS[0]));
            return 1;
        }

        if (strncmp(prefix, "spl.", 4) == 0) {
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

    /* Top-level additions: namespaces, language snippets, GUI widget snippets, and import snippets */
    emit(ctx, "spl.", "spl.", 9, "SPL package & UI aliases",
         "SPL namespace for spl.<file>.<tag> and UI aliases (spl.Button, spl.Window).");
    emit(ctx, "splv.", "splv.", 9, "SPL View (.splv) header",
         "SPL View header prefix (`splv.<name>.<tag>`) for declarative UI layouts.");
    emit(ctx, "spls.", "spls.", 9, "SPL Style (.spls) header",
         "SPL Style header prefix (`spls.<name>.<tag>`) for reusable theme/color/font tokens.");
    emit(ctx, "splc.", "splc.", 9, "SPL Component (.splc) header",
         "SPL Component header prefix (`splc.<name>.<tag>`) for reusable custom widgets.");

    emit_pkg_list(emit, ctx, LANG_SNIPPETS, sizeof(LANG_SNIPPETS) / sizeof(LANG_SNIPPETS[0]));
    emit_pkg_list(emit, ctx, GUI_SNIPPETS, sizeof(GUI_SNIPPETS) / sizeof(GUI_SNIPPETS[0]));
    emit_pkg_list(emit, ctx, IMPORT_SNIPPETS, sizeof(IMPORT_SNIPPETS) / sizeof(IMPORT_SNIPPETS[0]));
    spl_lsp_get_expanded_completions(emit, ctx);
    return 0;
}

int pkg_hover(const char *text, const char *word, const char **detail_out, const char **doc_out) {
    (void)text;
    if (!word || !detail_out || !doc_out) return 0;

    if (strcmp(word, "pos") == 0) {
        *detail_out = "pos(x: number, y: number) -> Pos";
        *doc_out = "Placement helper returning a 2D position (x, y) for UI widgets.";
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

    const char *d1 = strchr(word, '.');
    if (d1 && strchr(d1 + 1, '.') != NULL) {
        *detail_out = word;
        *doc_out = "Package symbol (`pack.age.fun`).";
        return 1;
    }

    return 0;
}
