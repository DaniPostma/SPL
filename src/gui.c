#define _POSIX_C_SOURCE 200809L
#include "gui.h"
#include "vm.h"
#include "coord_debug.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GUI_MAX_WIDGETS 1024
#define GUI_MAX_CHILDREN 128

struct GuiWidget {
    int id;
    GuiWidgetType type;
    char *text;
    char *placeholder;
    char *bg_color;
    char *fg_color;
    char *font_name;
    int font_size;
    int width;
    int height;
    int pos_x;
    int pos_y;
    bool has_pos;
    double min_val;
    double max_val;
    double num_val;
    GuiTheme theme;
    bool visible;
    int parent_id;
    int children[GUI_MAX_CHILDREN];
    int child_count;
    int draw_count;
    GuiCallback callback;
    void *userdata;
};

static GuiWidget g_widgets[GUI_MAX_WIDGETS];
static int g_widget_count = 0;
static bool g_initialized = false;
static bool g_headless = false;
static bool g_headless_forced = false;
static char g_last_alert[512] = {0};

static char *gui_strdup(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s);
    char *copy = (char *)malloc(len + 1);
    if (copy) memcpy(copy, s, len + 1);
    return copy;
}

static bool gui_detect_headless(void) {
    const char *env = getenv("SPL_GUI_HEADLESS");
    if (env && (strcmp(env, "1") == 0 || strcmp(env, "true") == 0)) {
        return true;
    }
    const char *disp = getenv("DISPLAY");
    const char *wdisp = getenv("WAYLAND_DISPLAY");
    if ((!disp || disp[0] == '\0') && (!wdisp || wdisp[0] == '\0')) {
        return true;
    }
    return false;
}

void gui_init(void) {
    if (g_initialized) return;
    memset(g_widgets, 0, sizeof(g_widgets));
    g_widget_count = 0;
    g_last_alert[0] = '\0';
    if (!g_headless_forced) {
        g_headless = gui_detect_headless();
    }
    g_initialized = true;
}

void gui_shutdown(void) {
    for (int i = 0; i < g_widget_count; i++) {
        free(g_widgets[i].text);
        free(g_widgets[i].placeholder);
        free(g_widgets[i].bg_color);
        free(g_widgets[i].fg_color);
        free(g_widgets[i].font_name);
        g_widgets[i].text = NULL;
        g_widgets[i].placeholder = NULL;
        g_widgets[i].bg_color = NULL;
        g_widgets[i].fg_color = NULL;
        g_widgets[i].font_name = NULL;
    }
    g_widget_count = 0;
    g_initialized = false;
}

void gui_set_headless(bool headless) {
    g_headless = headless;
    g_headless_forced = true;
}

bool gui_is_headless(void) {
    if (!g_initialized) gui_init();
    return g_headless;
}

const char *gui_backend_name(void) {
    if (gui_is_headless()) return "headless";
    return "tkinter-bridge";
}

static int alloc_widget(GuiWidgetType type) {
    if (!g_initialized) gui_init();
    if (g_widget_count >= GUI_MAX_WIDGETS) return -1;
    int id = g_widget_count++;
    GuiWidget *w = &g_widgets[id];
    memset(w, 0, sizeof(*w));
    w->id = id;
    w->type = type;
    w->parent_id = -1;
    w->theme = GUI_THEME_LIGHT;
    return id;
}

static GuiWidget *get_widget(int id) {
    if (id < 0 || id >= g_widget_count) return NULL;
    return &g_widgets[id];
}

int gui_window_create(const char *title, int width, int height) {
    int id = alloc_widget(GUI_WIDGET_WINDOW);
    if (id < 0) return -1;
    g_widgets[id].text = gui_strdup(title ? title : "SPL Window");
    g_widgets[id].width = width > 0 ? width : 640;
    g_widgets[id].height = height > 0 ? height : 480;
    return id;
}

int gui_button_create(const char *text, GuiCallback on_click, void *userdata) {
    int id = alloc_widget(GUI_WIDGET_BUTTON);
    if (id < 0) return -1;
    g_widgets[id].text = gui_strdup(text ? text : "Button");
    g_widgets[id].callback = on_click;
    g_widgets[id].userdata = userdata;
    return id;
}

int gui_label_create(const char *text) {
    int id = alloc_widget(GUI_WIDGET_LABEL);
    if (id < 0) return -1;
    g_widgets[id].text = gui_strdup(text ? text : "");
    return id;
}

int gui_input_create(const char *placeholder) {
    int id = alloc_widget(GUI_WIDGET_INPUT);
    if (id < 0) return -1;
    g_widgets[id].placeholder = gui_strdup(placeholder ? placeholder : "");
    g_widgets[id].text = gui_strdup("");
    return id;
}

int gui_box_create(void) {
    return alloc_widget(GUI_WIDGET_BOX);
}

int gui_row_create(void) {
    return alloc_widget(GUI_WIDGET_ROW);
}

int gui_col_create(void) {
    return alloc_widget(GUI_WIDGET_COL);
}

int gui_slider_create(double min_val, double max_val, GuiCallback on_change, void *userdata) {
    int id = alloc_widget(GUI_WIDGET_SLIDER);
    if (id < 0) return -1;
    g_widgets[id].min_val = min_val;
    g_widgets[id].max_val = max_val;
    g_widgets[id].num_val = min_val;
    g_widgets[id].callback = on_change;
    g_widgets[id].userdata = userdata;
    return id;
}

int gui_check_create(const char *text, GuiCallback on_change, void *userdata) {
    int id = alloc_widget(GUI_WIDGET_CHECK);
    if (id < 0) return -1;
    g_widgets[id].text = gui_strdup(text ? text : "");
    g_widgets[id].num_val = 0.0;
    g_widgets[id].callback = on_change;
    g_widgets[id].userdata = userdata;
    return id;
}

int gui_canvas_create(int width, int height) {
    int id = alloc_widget(GUI_WIDGET_CANVAS);
    if (id < 0) return -1;
    g_widgets[id].width = width > 0 ? width : 320;
    g_widgets[id].height = height > 0 ? height : 240;
    return id;
}

int gui_textarea_create(const char *placeholder, int width, int height) {
    int id = alloc_widget(GUI_WIDGET_TEXTAREA);
    if (id < 0) return -1;
    g_widgets[id].placeholder = gui_strdup(placeholder ? placeholder : "");
    g_widgets[id].text = gui_strdup("");
    g_widgets[id].width = width > 0 ? width : 40;
    g_widgets[id].height = height > 0 ? height : 8;
    return id;
}

int gui_dropdown_create(const char *options_csv, GuiCallback on_change, void *userdata) {
    int id = alloc_widget(GUI_WIDGET_DROPDOWN);
    if (id < 0) return -1;
    g_widgets[id].text = gui_strdup(options_csv ? options_csv : "Option 1");
    g_widgets[id].callback = on_change;
    g_widgets[id].userdata = userdata;
    return id;
}

int gui_progress_create(double value) {
    int id = alloc_widget(GUI_WIDGET_PROGRESS);
    if (id < 0) return -1;
    g_widgets[id].num_val = value;
    return id;
}

int gui_tabs_create(const char *names_csv) {
    int id = alloc_widget(GUI_WIDGET_TABS);
    if (id < 0) return -1;
    g_widgets[id].text = gui_strdup(names_csv ? names_csv : "Tab 1");
    return id;
}

int gui_modal_create(const char *title, const char *body) {
    int id = alloc_widget(GUI_WIDGET_MODAL);
    if (id < 0) return -1;
    g_widgets[id].text = gui_strdup(title ? title : "Modal");
    g_widgets[id].placeholder = gui_strdup(body ? body : "");
    return id;
}

void gui_alert(const char *message) {
    if (!g_initialized) gui_init();
    snprintf(g_last_alert, sizeof(g_last_alert), "%s", message ? message : "");
    if (gui_is_headless()) {
        return;
    }
    /* Non-headless: show a tkinter messagebox */
    FILE *fp = popen(
        "python3 -c \"import sys, tkinter as tk, tkinter.messagebox as mb; "
        "r = tk.Tk(); r.withdraw(); mb.showinfo('SPL Alert', sys.stdin.read()); r.destroy()\"",
        "w");
    if (fp) {
        fputs(g_last_alert, fp);
        pclose(fp);
    }
}

bool gui_add_child(int parent_id, int child_id) {
    GuiWidget *p = get_widget(parent_id);
    GuiWidget *c = get_widget(child_id);
    if (!p || !c || p == c) return false;
    if (p->child_count >= GUI_MAX_CHILDREN) return false;
    p->children[p->child_count++] = child_id;
    c->parent_id = parent_id;
    return true;
}

bool gui_window_set_theme(int win_id, const char *theme_name) {
    GuiWidget *w = get_widget(win_id);
    if (!w || w->type != GUI_WIDGET_WINDOW || !theme_name) return false;
    if (strcmp(theme_name, "dark") == 0) {
        w->theme = GUI_THEME_DARK;
        return true;
    }
    if (strcmp(theme_name, "light") == 0) {
        w->theme = GUI_THEME_LIGHT;
        return true;
    }
    return false;
}

bool gui_widget_set_text(int widget_id, const char *text) {
    GuiWidget *w = get_widget(widget_id);
    if (!w) return false;
    free(w->text);
    w->text = gui_strdup(text ? text : "");
    return true;
}

const char *gui_widget_get_text(int widget_id) {
    GuiWidget *w = get_widget(widget_id);
    if (!w || !w->text) return "";
    return w->text;
}

bool gui_widget_set_value(int widget_id, double value) {
    GuiWidget *w = get_widget(widget_id);
    if (!w) return false;
    w->num_val = value;
    return true;
}

double gui_widget_get_value(int widget_id) {
    GuiWidget *w = get_widget(widget_id);
    if (!w) return 0.0;
    return w->num_val;
}

bool gui_widget_set_pos(int widget_id, int x, int y) {
    GuiWidget *w = get_widget(widget_id);
    if (!w) return false;
    w->pos_x = x;
    w->pos_y = y;
    w->has_pos = true;
    return true;
}

bool gui_widget_get_pos(int widget_id, int *x, int *y) {
    GuiWidget *w = get_widget(widget_id);
    if (!w || !w->has_pos) return false;
    if (x) *x = w->pos_x;
    if (y) *y = w->pos_y;
    return true;
}

bool gui_widget_set_bg(int widget_id, const char *color) {
    GuiWidget *w = get_widget(widget_id);
    if (!w) return false;
    free(w->bg_color);
    w->bg_color = gui_strdup(color ? color : "");
    return true;
}

bool gui_widget_set_fg(int widget_id, const char *color) {
    GuiWidget *w = get_widget(widget_id);
    if (!w) return false;
    free(w->fg_color);
    w->fg_color = gui_strdup(color ? color : "");
    return true;
}

bool gui_widget_set_size(int widget_id, int w, int h) {
    GuiWidget *gw = get_widget(widget_id);
    if (!gw) return false;
    gw->width = w;
    gw->height = h;
    return true;
}

bool gui_widget_set_font(int widget_id, const char *name, int size) {
    GuiWidget *w = get_widget(widget_id);
    if (!w) return false;
    free(w->font_name);
    w->font_name = gui_strdup(name ? name : "Sans");
    w->font_size = size > 0 ? size : 12;
    return true;
}

bool gui_canvas_clear(int canvas_id) {
    GuiWidget *w = get_widget(canvas_id);
    if (!w || w->type != GUI_WIDGET_CANVAS) return false;
    w->draw_count = 0;
    return true;
}

bool gui_canvas_rect(int canvas_id, int x, int y, int w, int h, const char *color) {
    (void)x; (void)y; (void)w; (void)h; (void)color;
    GuiWidget *cw = get_widget(canvas_id);
    if (!cw || cw->type != GUI_WIDGET_CANVAS) return false;
    cw->draw_count++;
    return true;
}

bool gui_canvas_circle(int canvas_id, int x, int y, int r, const char *color) {
    (void)x; (void)y; (void)r; (void)color;
    GuiWidget *cw = get_widget(canvas_id);
    if (!cw || cw->type != GUI_WIDGET_CANVAS) return false;
    cw->draw_count++;
    return true;
}

bool gui_canvas_line(int canvas_id, int x1, int y1, int x2, int y2, const char *color) {
    (void)x1; (void)y1; (void)x2; (void)y2; (void)color;
    GuiWidget *cw = get_widget(canvas_id);
    if (!cw || cw->type != GUI_WIDGET_CANVAS) return false;
    cw->draw_count++;
    return true;
}

bool gui_canvas_text(int canvas_id, int x, int y, const char *text, const char *color) {
    (void)x; (void)y; (void)text; (void)color;
    GuiWidget *cw = get_widget(canvas_id);
    if (!cw || cw->type != GUI_WIDGET_CANVAS) return false;
    cw->draw_count++;
    return true;
}

static void emit_py_str(FILE *fp, const char *s) {
    fputc('"', fp);
    if (s) {
        for (const char *p = s; *p; p++) {
            if (*p == '"' || *p == '\\') {
                fputc('\\', fp);
                fputc(*p, fp);
            } else if (*p == '\n') {
                fputs("\\n", fp);
            } else if (*p == '\r') {
                fputs("\\r", fp);
            } else {
                fputc(*p, fp);
            }
        }
    }
    fputc('"', fp);
}

static void emit_tk_place_or_pack(FILE *fp, int id, int parent_id, GuiWidget *w, const char *pack_opts) {
    if (w->has_pos) {
        fprintf(fp, "w_%d.place(x=%d, y=%d)\n", id, w->pos_x, w->pos_y);
    } else {
        GuiWidget *pw = get_widget(parent_id);
        if (pw && pw->type == GUI_WIDGET_ROW) {
            fprintf(fp, "w_%d.pack(side='left', padx=4, pady=4)\n", id);
        } else {
            fprintf(fp, "w_%d.pack(%s)\n", id, pack_opts);
        }
    }
}

static void emit_tk_style(FILE *fp, int id, GuiWidget *w) {
    if (!w) return;
    if (w->bg_color && w->bg_color[0]) {
        fprintf(fp, "w_%d.configure(bg=", id);
        emit_py_str(fp, w->bg_color);
        fputs(")\n", fp);
    }
    if (w->fg_color && w->fg_color[0]) {
        fprintf(fp, "w_%d.configure(fg=", id);
        emit_py_str(fp, w->fg_color);
        fputs(")\n", fp);
    }
    if (w->font_name && w->font_name[0]) {
        fprintf(fp, "w_%d.configure(font=(", id);
        emit_py_str(fp, w->font_name);
        fprintf(fp, ", %d))\n", w->font_size > 0 ? w->font_size : 12);
    }
}

static void emit_tk_widget(FILE *fp, int id, int parent_id, int win_id) {
    GuiWidget *w = get_widget(id);
    if (!w) return;
    char pvar[32];
    if (parent_id < 0 || parent_id == win_id) {
        snprintf(pvar, sizeof(pvar), "root");
    } else {
        snprintf(pvar, sizeof(pvar), "w_%d", parent_id);
    }
    switch (w->type) {
        case GUI_WIDGET_WINDOW:
            fputs("root.title(", fp);
            emit_py_str(fp, w->text ? w->text : "SPL Window");
            fputs(")\n", fp);
            fprintf(fp, "root.geometry('%dx%d')\n", w->width, w->height);
            if (w->theme == GUI_THEME_DARK) {
                fprintf(fp, "root.configure(bg='#1e1e1e')\n");
            } else if (w->bg_color && w->bg_color[0]) {
                fputs("root.configure(bg=", fp);
                emit_py_str(fp, w->bg_color);
                fputs(")\n", fp);
            }
            break;
        case GUI_WIDGET_BUTTON:
            fprintf(fp, "w_%d = tk.Button(%s, text=", id, pvar);
            emit_py_str(fp, w->text ? w->text : "Button");
            fputs(")\n", fp);
            emit_tk_style(fp, id, w);
            emit_tk_place_or_pack(fp, id, parent_id, w, "padx=4, pady=4");
            break;
        case GUI_WIDGET_LABEL:
            fprintf(fp, "w_%d = tk.Label(%s, text=", id, pvar);
            emit_py_str(fp, w->text ? w->text : "");
            fputs(")\n", fp);
            emit_tk_style(fp, id, w);
            emit_tk_place_or_pack(fp, id, parent_id, w, "padx=4, pady=4");
            break;
        case GUI_WIDGET_INPUT:
            fprintf(fp, "w_%d = tk.Entry(%s)\n", id, pvar);
            if (w->placeholder && w->placeholder[0]) {
                fprintf(fp, "w_%d.insert(0, ", id);
                emit_py_str(fp, w->placeholder);
                fputs(")\n", fp);
            }
            emit_tk_style(fp, id, w);
            emit_tk_place_or_pack(fp, id, parent_id, w, "padx=4, pady=4");
            break;
        case GUI_WIDGET_BOX:
        case GUI_WIDGET_ROW:
        case GUI_WIDGET_COL:
            fprintf(fp, "w_%d = tk.Frame(%s)\n", id, pvar);
            emit_tk_style(fp, id, w);
            emit_tk_place_or_pack(fp, id, parent_id, w, "fill='both', expand=True, padx=4, pady=4");
            break;
        case GUI_WIDGET_SLIDER:
            fprintf(fp, "w_%d = tk.Scale(%s, from_=%g, to=%g, orient='horizontal')\n",
                    id, pvar, w->min_val, w->max_val);
            emit_tk_style(fp, id, w);
            emit_tk_place_or_pack(fp, id, parent_id, w, "padx=4, pady=4");
            break;
        case GUI_WIDGET_CHECK:
            fprintf(fp, "w_%d = tk.Checkbutton(%s, text=", id, pvar);
            emit_py_str(fp, w->text ? w->text : "");
            fputs(")\n", fp);
            emit_tk_style(fp, id, w);
            emit_tk_place_or_pack(fp, id, parent_id, w, "padx=4, pady=4");
            break;
        case GUI_WIDGET_CANVAS:
            fprintf(fp, "w_%d = tk.Canvas(%s, width=%d, height=%d)\n",
                    id, pvar, w->width, w->height);
            emit_tk_style(fp, id, w);
            emit_tk_place_or_pack(fp, id, parent_id, w, "padx=4, pady=4");
            break;
        case GUI_WIDGET_TEXTAREA:
            fprintf(fp, "w_%d = tk.Text(%s, width=%d, height=%d)\n",
                    id, pvar, w->width > 0 ? w->width : 40, w->height > 0 ? w->height : 8);
            emit_tk_style(fp, id, w);
            emit_tk_place_or_pack(fp, id, parent_id, w, "padx=4, pady=4");
            break;
        case GUI_WIDGET_DROPDOWN: {
            const char *csv = (w->text && w->text[0]) ? w->text : "Option 1";
            char *copy = gui_strdup(csv);
            char *tok = copy ? strtok(copy, ",") : NULL;
            fprintf(fp, "v_%d = tk.StringVar(value=", id);
            emit_py_str(fp, tok ? tok : "Option 1");
            fputs(")\n", fp);
            fprintf(fp, "w_%d = tk.OptionMenu(%s, v_%d", id, pvar, id);
            while (tok) {
                while (*tok == ' ') tok++;
                fputs(", ", fp);
                emit_py_str(fp, tok);
                tok = strtok(NULL, ",");
            }
            fputs(")\n", fp);
            free(copy);
            emit_tk_style(fp, id, w);
            emit_tk_place_or_pack(fp, id, parent_id, w, "padx=4, pady=4");
            break;
        }
        case GUI_WIDGET_PROGRESS:
            fprintf(fp, "w_%d = tk.Scale(%s, from_=0, to=100, orient='horizontal')\n", id, pvar);
            fprintf(fp, "w_%d.set(%g)\n", id, w->num_val);
            emit_tk_style(fp, id, w);
            emit_tk_place_or_pack(fp, id, parent_id, w, "padx=4, pady=4");
            break;
        case GUI_WIDGET_TABS:
            fprintf(fp, "w_%d = tk.Frame(%s)\n", id, pvar);
            emit_tk_style(fp, id, w);
            emit_tk_place_or_pack(fp, id, parent_id, w, "fill='both', expand=True, padx=4, pady=4");
            break;
        case GUI_WIDGET_MODAL:
            fprintf(fp, "w_%d = tk.Toplevel(%s)\nw_%d.title(", id, pvar, id);
            emit_py_str(fp, w->text ? w->text : "Modal");
            fputs(")\n", fp);
            break;
    }
    for (int i = 0; i < w->child_count; i++) {
        emit_tk_widget(fp, w->children[i], id, win_id);
    }
}

bool gui_window_show(int win_id) {
    GuiWidget *w = get_widget(win_id);
    if (!w || w->type != GUI_WIDGET_WINDOW) return false;
    w->visible = true;
    if (gui_is_headless()) {
        const char *env = getenv("SPL_GUI_HEADLESS");
        if (!g_headless_forced && (!env || (strcmp(env, "1") != 0 && strcmp(env, "true") != 0))) {
            fprintf(stderr, "error: cannot open GUI window (no DISPLAY or WAYLAND_DISPLAY set)\n");
            fprintf(stderr, "help: install python3-tk or set DISPLAY (or set SPL_GUI_HEADLESS=1)\n");
        }
        return true;
    }
    FILE *fp = popen("python3 -", "w");
    if (!fp) {
        fprintf(stderr, "error: failed to start python3 for Tkinter GUI\n");
        fprintf(stderr, "help: install python3-tk or set DISPLAY\n");
        return false;
    }
    fprintf(fp, "import sys\ntry:\n    import tkinter as tk\nexcept ImportError as e:\n"
                "    sys.stderr.write('error: python3 tkinter is not installed (' + str(e) + ')\\n')\n"
                "    sys.stderr.write('help: install python3-tk or set DISPLAY\\n')\n"
                "    sys.exit(1)\nroot = tk.Tk()\n");
    emit_tk_widget(fp, win_id, -1, win_id);
    if (w->child_count == 0) {
        for (int i = 0; i < g_widget_count; i++) {
            if (i != win_id && g_widgets[i].parent_id == -1 && g_widgets[i].type != GUI_WIDGET_WINDOW) {
                emit_tk_widget(fp, i, win_id, win_id);
            }
        }
    }
    if (coord_debug_is_enabled()) {
        fprintf(fp,
            "_cd_state = {'x': 0, 'y': 0, 'locked': False}\n"
            "_cd_lbl = tk.Label(root, text='[coord] click to copy pos(x, y)', bg='#222', fg='#0f0')\n"
            "_cd_lbl.place(x=4, y=4)\n"
            "def _cd_update(x, y):\n"
            "    _cd_state['x'] = x; _cd_state['y'] = y\n"
            "    s = f'pos({x}, {y})'\n"
            "    root.clipboard_clear(); root.clipboard_append(s)\n"
            "    _cd_lbl.configure(text=f'[coord] {s} (copied)')\n"
            "def _cd_lclick(e): _cd_update(e.x, e.y)\n"
            "def _cd_rclick(e): _cd_state['locked'] = True; _cd_update(e.x, e.y)\n"
            "def _cd_nudge(dx, dy):\n"
            "    if _cd_state['locked']: _cd_update(_cd_state['x'] + dx, _cd_state['y'] + dy)\n"
            "root.bind('<Button-1>', _cd_lclick)\n"
            "root.bind('<Button-3>', _cd_rclick)\n"
            "root.bind('<Up>', lambda e: _cd_nudge(0, -1))\n"
            "root.bind('<Down>', lambda e: _cd_nudge(0, 1))\n"
            "root.bind('<Left>', lambda e: _cd_nudge(-1, 0))\n"
            "root.bind('<Right>', lambda e: _cd_nudge(1, 0))\n");
    }
    fprintf(fp, "root.mainloop()\n");
    int rc = pclose(fp);
    if (rc != 0) {
        fprintf(stderr, "error: GUI window exited with status %d\n", rc);
        fprintf(stderr, "help: install python3-tk or set DISPLAY\n");
        return false;
    }
    return true;
}

int gui_widget_count(void) {
    return g_widget_count;
}

GuiWidgetType gui_widget_type(int widget_id) {
    GuiWidget *w = get_widget(widget_id);
    if (!w) return GUI_WIDGET_WINDOW;
    return w->type;
}

bool gui_headless_simulate_click(int widget_id) {
    GuiWidget *w = get_widget(widget_id);
    if (!w || !w->callback) return false;
    w->callback(widget_id, w->text ? w->text : "", w->num_val, w->userdata);
    return true;
}

bool gui_headless_simulate_change(int widget_id, const char *str_val, double num_val) {
    GuiWidget *w = get_widget(widget_id);
    if (!w) return false;
    if (str_val) {
        free(w->text);
        w->text = gui_strdup(str_val);
    }
    w->num_val = num_val;
    if (w->callback) {
        w->callback(widget_id, w->text ? w->text : "", w->num_val, w->userdata);
    }
    return true;
}

const char *gui_headless_last_alert(void) {
    return g_last_alert;
}

int gui_headless_draw_count(int canvas_id) {
    GuiWidget *w = get_widget(canvas_id);
    if (!w || w->type != GUI_WIDGET_CANVAS) return -1;
    return w->draw_count;
}

typedef struct {
    SplVM *vm;
    SplValue fn;
} SplGuiCallbackCtx;

static void spl_gui_vm_callback(int widget_id, const char *str_val, double num_val, void *userdata) {
    (void)widget_id;
    SplGuiCallbackCtx *ctx = (SplGuiCallbackCtx *)userdata;
    if (!ctx || !ctx->vm) return;
    SplValue args[2];
    args[0] = spl_val_cstr(str_val ? str_val : "");
    args[1] = spl_val_float(num_val);
    SplValue res = spl_vm_call(ctx->vm, ctx->fn, 2, args);
    spl_val_release(args[0]);
    spl_val_release(args[1]);
    spl_val_release(res);
}

static int extract_widget_id(int argc, SplValue *args, int fallback_id) {
    if (argc >= 1 && args[0].type == VAL_MAP) {
        bool found = false;
        SplValue idv = spl_map_get(args[0], "_id", &found);
        if (found && idv.type == VAL_INT) {
            return (int)idv.as.int_val;
        }
    }
    return fallback_id;
}

static double val_to_double(SplValue v) {
    if (v.type == VAL_INT) return (double)v.as.int_val;
    if (v.type == VAL_FLOAT) return v.as.float_val;
    if (v.type == VAL_BOOL) return v.as.bool_val ? 1.0 : 0.0;
    return 0.0;
}

static SplValue vm_win_show(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    int id = extract_widget_id(argc, args, 0);
    return spl_val_bool(gui_window_show(id));
}

static SplValue vm_win_theme(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    int id = 0;
    const char *theme = "light";
    if (argc >= 2 && args[0].type == VAL_MAP && args[1].type == VAL_STRING) {
        id = extract_widget_id(argc, args, 0);
        theme = args[1].as.str_val->data;
    } else if (argc >= 1 && args[0].type == VAL_STRING) {
        theme = args[0].as.str_val->data;
    }
    return spl_val_bool(gui_window_set_theme(id, theme));
}

static SplValue vm_widget_add(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    if (argc >= 2 && args[0].type == VAL_MAP && args[1].type == VAL_MAP) {
        int pid = extract_widget_id(1, &args[0], -1);
        int cid = extract_widget_id(1, &args[1], -1);
        return spl_val_bool(gui_add_child(pid, cid));
    }
    return spl_val_bool(false);
}

static SplValue vm_widget_set_text(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    if (argc >= 2 && args[0].type == VAL_MAP && args[1].type == VAL_STRING) {
        int id = extract_widget_id(1, &args[0], -1);
        return spl_val_bool(gui_widget_set_text(id, args[1].as.str_val->data));
    }
    return spl_val_bool(false);
}

static SplValue vm_widget_get_text(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    int id = extract_widget_id(argc, args, -1);
    return spl_val_cstr(gui_widget_get_text(id));
}

static SplValue vm_widget_pos(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    int id = -1;
    int x = 0, y = 0;
    if (argc >= 3 && args[0].type == VAL_MAP) {
        id = extract_widget_id(1, &args[0], -1);
        x = (int)val_to_double(args[1]);
        y = (int)val_to_double(args[2]);
    } else if (argc >= 2) {
        x = (int)val_to_double(args[0]);
        y = (int)val_to_double(args[1]);
    }
    return spl_val_bool(gui_widget_set_pos(id, x, y));
}

static SplValue vm_widget_bg(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    if (argc >= 2 && args[0].type == VAL_MAP && args[1].type == VAL_STRING) {
        return spl_val_bool(gui_widget_set_bg(extract_widget_id(1, &args[0], -1), args[1].as.str_val->data));
    }
    return spl_val_bool(false);
}

static SplValue vm_widget_fg(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    if (argc >= 2 && args[0].type == VAL_MAP && args[1].type == VAL_STRING) {
        return spl_val_bool(gui_widget_set_fg(extract_widget_id(1, &args[0], -1), args[1].as.str_val->data));
    }
    return spl_val_bool(false);
}

static SplValue vm_widget_size(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    if (argc >= 3 && args[0].type == VAL_MAP) {
        return spl_val_bool(gui_widget_set_size(extract_widget_id(1, &args[0], -1),
                                                (int)val_to_double(args[1]),
                                                (int)val_to_double(args[2])));
    }
    return spl_val_bool(false);
}

static SplValue vm_widget_font(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    if (argc >= 3 && args[0].type == VAL_MAP && args[1].type == VAL_STRING) {
        return spl_val_bool(gui_widget_set_font(extract_widget_id(1, &args[0], -1),
                                                args[1].as.str_val->data,
                                                (int)val_to_double(args[2])));
    }
    return spl_val_bool(false);
}

static SplValue make_widget_object(int id) {
    SplValue obj = spl_val_map();
    spl_map_set(obj, "_id", spl_val_int(id));
    spl_map_set(obj, "show", spl_val_native(vm_win_show, "show"));
    spl_map_set(obj, "theme", spl_val_native(vm_win_theme, "theme"));
    spl_map_set(obj, "add", spl_val_native(vm_widget_add, "add"));
    spl_map_set(obj, "set_text", spl_val_native(vm_widget_set_text, "set_text"));
    spl_map_set(obj, "get_text", spl_val_native(vm_widget_get_text, "get_text"));
    spl_map_set(obj, "pos", spl_val_native(vm_widget_pos, "pos"));
    spl_map_set(obj, "bg", spl_val_native(vm_widget_bg, "bg"));
    spl_map_set(obj, "fg", spl_val_native(vm_widget_fg, "fg"));
    spl_map_set(obj, "size", spl_val_native(vm_widget_size, "size"));
    spl_map_set(obj, "font", spl_val_native(vm_widget_font, "font"));
    return obj;
}

static SplValue vm_df_window(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    const char *title = (argc >= 1 && args[0].type == VAL_STRING) ? args[0].as.str_val->data : "SPL Window";
    int w = (argc >= 2) ? (int)val_to_double(args[1]) : 640;
    int h = (argc >= 3) ? (int)val_to_double(args[2]) : 480;
    return make_widget_object(gui_window_create(title, w, h));
}

static SplValue vm_df_button(SplVM *vm, int argc, SplValue *args) {
    const char *text = (argc >= 1 && args[0].type == VAL_STRING) ? args[0].as.str_val->data : "Button";
    SplGuiCallbackCtx *ctx = NULL;
    if (argc >= 2 && (args[1].type == VAL_FN || args[1].type == VAL_NATIVE)) {
        ctx = (SplGuiCallbackCtx *)malloc(sizeof(SplGuiCallbackCtx));
        if (ctx) {
            ctx->vm = vm;
            ctx->fn = spl_val_retain(args[1]);
        }
    }
    return make_widget_object(gui_button_create(text, ctx ? spl_gui_vm_callback : NULL, ctx));
}

static SplValue vm_df_label(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    const char *text = (argc >= 1 && args[0].type == VAL_STRING) ? args[0].as.str_val->data : "";
    return make_widget_object(gui_label_create(text));
}

static SplValue vm_df_input(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    const char *ph = (argc >= 1 && args[0].type == VAL_STRING) ? args[0].as.str_val->data : "";
    return make_widget_object(gui_input_create(ph));
}

static SplValue vm_df_box(SplVM *vm, int argc, SplValue *args) {
    (void)vm; (void)argc; (void)args;
    return make_widget_object(gui_box_create());
}

static SplValue vm_df_row(SplVM *vm, int argc, SplValue *args) {
    (void)vm; (void)argc; (void)args;
    return make_widget_object(gui_row_create());
}

static SplValue vm_df_col(SplVM *vm, int argc, SplValue *args) {
    (void)vm; (void)argc; (void)args;
    return make_widget_object(gui_col_create());
}

static SplValue vm_df_slider(SplVM *vm, int argc, SplValue *args) {
    double min_v = (argc >= 1) ? val_to_double(args[0]) : 0.0;
    double max_v = (argc >= 2) ? val_to_double(args[1]) : 100.0;
    SplGuiCallbackCtx *ctx = NULL;
    if (argc >= 3 && (args[2].type == VAL_FN || args[2].type == VAL_NATIVE)) {
        ctx = (SplGuiCallbackCtx *)malloc(sizeof(SplGuiCallbackCtx));
        if (ctx) {
            ctx->vm = vm;
            ctx->fn = spl_val_retain(args[2]);
        }
    }
    return make_widget_object(gui_slider_create(min_v, max_v, ctx ? spl_gui_vm_callback : NULL, ctx));
}

static SplValue vm_df_check(SplVM *vm, int argc, SplValue *args) {
    const char *text = (argc >= 1 && args[0].type == VAL_STRING) ? args[0].as.str_val->data : "";
    SplGuiCallbackCtx *ctx = NULL;
    if (argc >= 2 && (args[1].type == VAL_FN || args[1].type == VAL_NATIVE)) {
        ctx = (SplGuiCallbackCtx *)malloc(sizeof(SplGuiCallbackCtx));
        if (ctx) {
            ctx->vm = vm;
            ctx->fn = spl_val_retain(args[1]);
        }
    }
    return make_widget_object(gui_check_create(text, ctx ? spl_gui_vm_callback : NULL, ctx));
}

static SplValue vm_df_canvas(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    int w = (argc >= 1) ? (int)val_to_double(args[0]) : 320;
    int h = (argc >= 2) ? (int)val_to_double(args[1]) : 240;
    return make_widget_object(gui_canvas_create(w, h));
}

static SplValue vm_df_alert(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    const char *msg = (argc >= 1 && args[0].type == VAL_STRING) ? args[0].as.str_val->data : "";
    gui_alert(msg);
    return spl_val_null();
}

static SplValue vm_df_textarea(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    const char *ph = (argc >= 1 && args[0].type == VAL_STRING) ? args[0].as.str_val->data : "";
    int w = (argc >= 2) ? (int)val_to_double(args[1]) : 40;
    int h = (argc >= 3) ? (int)val_to_double(args[2]) : 8;
    return make_widget_object(gui_textarea_create(ph, w, h));
}

static SplValue vm_df_dropdown(SplVM *vm, int argc, SplValue *args) {
    const char *opts = (argc >= 1 && args[0].type == VAL_STRING) ? args[0].as.str_val->data : "Option 1";
    SplGuiCallbackCtx *ctx = NULL;
    if (argc >= 2 && (args[1].type == VAL_FN || args[1].type == VAL_NATIVE)) {
        ctx = (SplGuiCallbackCtx *)malloc(sizeof(SplGuiCallbackCtx));
        if (ctx) {
            ctx->vm = vm;
            ctx->fn = spl_val_retain(args[1]);
        }
    }
    return make_widget_object(gui_dropdown_create(opts, ctx ? spl_gui_vm_callback : NULL, ctx));
}

static SplValue vm_df_progress(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    double v = (argc >= 1) ? val_to_double(args[0]) : 0.0;
    return make_widget_object(gui_progress_create(v));
}

static SplValue vm_df_tabs(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    const char *names = (argc >= 1 && args[0].type == VAL_STRING) ? args[0].as.str_val->data : "Tab 1";
    return make_widget_object(gui_tabs_create(names));
}

static SplValue vm_df_modal(SplVM *vm, int argc, SplValue *args) {
    (void)vm;
    const char *title = (argc >= 1 && args[0].type == VAL_STRING) ? args[0].as.str_val->data : "Modal";
    const char *body = (argc >= 2 && args[1].type == VAL_STRING) ? args[1].as.str_val->data : "";
    return make_widget_object(gui_modal_create(title, body));
}

void spl_gui_register(SplVM *vm) {
    if (!vm) return;
    gui_init();
    spl_vm_register_method(vm, "df", "Window", vm_df_window);
    spl_vm_register_method(vm, "df", "Button", vm_df_button);
    spl_vm_register_method(vm, "df", "Label", vm_df_label);
    spl_vm_register_method(vm, "df", "Input", vm_df_input);
    spl_vm_register_method(vm, "df", "Box", vm_df_box);
    spl_vm_register_method(vm, "df", "Row", vm_df_row);
    spl_vm_register_method(vm, "df", "Col", vm_df_col);
    spl_vm_register_method(vm, "df", "Slider", vm_df_slider);
    spl_vm_register_method(vm, "df", "Check", vm_df_check);
    spl_vm_register_method(vm, "df", "Canvas", vm_df_canvas);
    spl_vm_register_method(vm, "df", "Alert", vm_df_alert);
    spl_vm_register_method(vm, "df", "Textarea", vm_df_textarea);
    spl_vm_register_method(vm, "df", "Dropdown", vm_df_dropdown);
    spl_vm_register_method(vm, "df", "Progress", vm_df_progress);
    spl_vm_register_method(vm, "df", "Tabs", vm_df_tabs);
    spl_vm_register_method(vm, "df", "Modal", vm_df_modal);

    /* Register spl.* aliases alongside df.* */
    spl_vm_register_method(vm, "spl", "Window", vm_df_window);
    spl_vm_register_method(vm, "spl", "Button", vm_df_button);
    spl_vm_register_method(vm, "spl", "Label", vm_df_label);
    spl_vm_register_method(vm, "spl", "Input", vm_df_input);
    spl_vm_register_method(vm, "spl", "Box", vm_df_box);
    spl_vm_register_method(vm, "spl", "Row", vm_df_row);
    spl_vm_register_method(vm, "spl", "Col", vm_df_col);
    spl_vm_register_method(vm, "spl", "Slider", vm_df_slider);
    spl_vm_register_method(vm, "spl", "Check", vm_df_check);
    spl_vm_register_method(vm, "spl", "Canvas", vm_df_canvas);
    spl_vm_register_method(vm, "spl", "Alert", vm_df_alert);
    spl_vm_register_method(vm, "spl", "Textarea", vm_df_textarea);
    spl_vm_register_method(vm, "spl", "Dropdown", vm_df_dropdown);
    spl_vm_register_method(vm, "spl", "Progress", vm_df_progress);
    spl_vm_register_method(vm, "spl", "Tabs", vm_df_tabs);
    spl_vm_register_method(vm, "spl", "Modal", vm_df_modal);
}
