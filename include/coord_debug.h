#ifndef SPL_COORD_DEBUG_H
#define SPL_COORD_DEBUG_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    COORD_KEY_UP = 0,
    COORD_KEY_DOWN,
    COORD_KEY_LEFT,
    COORD_KEY_RIGHT
} CoordDebugKey;

typedef struct {
    bool enabled;
    bool headless;
    bool locked;
    int target_widget_id;
    int x;
    int y;
    bool overlay_visible;
    char last_snippet[64];
    char overlay_text[128];
} CoordDebugState;

/* Lifecycle & configuration */
void coord_debug_init(void);
void coord_debug_shutdown(void);
void coord_debug_set_enabled(bool enabled);
bool coord_debug_is_enabled(void);
void coord_debug_set_headless(bool headless);
bool coord_debug_is_headless(void);

/* Snippet formatting & clipboard */
void coord_debug_format_snippet(int x, int y, char *buf, size_t buf_size);
bool coord_debug_copy_to_clipboard(const char *text);

/* Event handling & headless simulation API */
bool coord_debug_handle_left_click(int x, int y, int widget_id);
bool coord_debug_handle_right_click(int x, int y, int widget_id);
bool coord_debug_handle_key(CoordDebugKey key);
void coord_debug_unlock(void);
void coord_debug_hide_overlay(void);

/* State inspection */
const CoordDebugState *coord_debug_get_state(void);
const char *coord_debug_last_snippet(void);
const char *coord_debug_overlay_text(void);
bool coord_debug_is_locked(void);
bool coord_debug_is_overlay_visible(void);
int coord_debug_x(void);
int coord_debug_y(void);
int coord_debug_target_widget(void);

#ifdef __cplusplus
}
#endif

#endif /* SPL_COORD_DEBUG_H */
