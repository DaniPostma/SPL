#define _POSIX_C_SOURCE 200809L
#include "coord_debug.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static CoordDebugState g_state;

static void update_overlay_and_clipboard(void) {
    coord_debug_format_snippet(g_state.x, g_state.y,
                               g_state.last_snippet, sizeof(g_state.last_snippet));

    if (g_state.locked) {
        if (g_state.target_widget_id >= 0) {
            snprintf(g_state.overlay_text, sizeof(g_state.overlay_text),
                     "[COORD LOCKED] %s (widget #%d)",
                     g_state.last_snippet, g_state.target_widget_id);
        } else {
            snprintf(g_state.overlay_text, sizeof(g_state.overlay_text),
                     "[COORD LOCKED] %s", g_state.last_snippet);
        }
    } else {
        if (g_state.target_widget_id >= 0) {
            snprintf(g_state.overlay_text, sizeof(g_state.overlay_text),
                     "[COORD] %s (widget #%d)",
                     g_state.last_snippet, g_state.target_widget_id);
        } else {
            snprintf(g_state.overlay_text, sizeof(g_state.overlay_text),
                     "[COORD] %s", g_state.last_snippet);
        }
    }

    g_state.overlay_visible = true;
    coord_debug_copy_to_clipboard(g_state.last_snippet);
}

void coord_debug_init(void) {
    memset(&g_state, 0, sizeof(g_state));
    g_state.target_widget_id = -1;
}

void coord_debug_shutdown(void) {
    memset(&g_state, 0, sizeof(g_state));
    g_state.target_widget_id = -1;
}

void coord_debug_set_enabled(bool enabled) {
    g_state.enabled = enabled;
    if (!enabled) {
        g_state.locked = false;
        g_state.overlay_visible = false;
    }
}

bool coord_debug_is_enabled(void) {
    return g_state.enabled;
}

void coord_debug_set_headless(bool headless) {
    g_state.headless = headless;
}

bool coord_debug_is_headless(void) {
    return g_state.headless;
}

void coord_debug_format_snippet(int x, int y, char *buf, size_t buf_size) {
    if (!buf || buf_size == 0) return;
    snprintf(buf, buf_size, "pos(%d, %d)", x, y);
}

static bool try_pipe_command(const char *cmd, const char *text) {
    FILE *fp = popen(cmd, "w");
    if (!fp) return false;
    size_t len = strlen(text);
    size_t written = fwrite(text, 1, len, fp);
    int rc = pclose(fp);
    return (written == len && rc == 0);
}

bool coord_debug_copy_to_clipboard(const char *text) {
    if (!text) return false;

    if (g_state.headless) {
        return true;
    }

    bool copied = false;
    if (try_pipe_command("xclip -selection clipboard 2>/dev/null", text)) {
        copied = true;
    } else if (try_pipe_command("xsel --clipboard --input 2>/dev/null", text)) {
        copied = true;
    } else if (try_pipe_command(
                   "python3 -c \"import sys, tkinter as tk; r=tk.Tk(); r.withdraw(); "
                   "r.clipboard_clear(); r.clipboard_append(sys.stdin.read()); "
                   "r.update(); r.destroy()\" 2>/dev/null",
                   text)) {
        copied = true;
    }

    printf("[coord-debug] %s%s\n", text, copied ? " (copied)" : " (stdout)");
    fflush(stdout);
    return true;
}

bool coord_debug_handle_left_click(int x, int y, int widget_id) {
    if (!g_state.enabled) return false;
    g_state.x = x;
    g_state.y = y;
    g_state.target_widget_id = widget_id;
    g_state.locked = false;
    update_overlay_and_clipboard();
    return true;
}

bool coord_debug_handle_right_click(int x, int y, int widget_id) {
    if (!g_state.enabled) return false;
    g_state.x = x;
    g_state.y = y;
    g_state.target_widget_id = widget_id;
    g_state.locked = true;
    update_overlay_and_clipboard();
    return true;
}

bool coord_debug_handle_key(CoordDebugKey key) {
    if (!g_state.enabled || !g_state.locked) return false;

    switch (key) {
        case COORD_KEY_UP:
            g_state.y -= 1;
            break;
        case COORD_KEY_DOWN:
            g_state.y += 1;
            break;
        case COORD_KEY_LEFT:
            g_state.x -= 1;
            break;
        case COORD_KEY_RIGHT:
            g_state.x += 1;
            break;
        default:
            return false;
    }

    update_overlay_and_clipboard();
    return true;
}

void coord_debug_unlock(void) {
    g_state.locked = false;
    if (g_state.overlay_visible) {
        update_overlay_and_clipboard();
    }
}

void coord_debug_hide_overlay(void) {
    g_state.overlay_visible = false;
}

const CoordDebugState *coord_debug_get_state(void) {
    return &g_state;
}

const char *coord_debug_last_snippet(void) {
    return g_state.last_snippet;
}

const char *coord_debug_overlay_text(void) {
    return g_state.overlay_text;
}

bool coord_debug_is_locked(void) {
    return g_state.locked;
}

bool coord_debug_is_overlay_visible(void) {
    return g_state.overlay_visible;
}

int coord_debug_x(void) {
    return g_state.x;
}

int coord_debug_y(void) {
    return g_state.y;
}

int coord_debug_target_widget(void) {
    return g_state.target_widget_id;
}
