#ifndef SPL_GUI_H
#define SPL_GUI_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Forward declaration for VM integration */
typedef struct SplVM SplVM;

typedef enum {
    GUI_WIDGET_WINDOW = 0,
    GUI_WIDGET_BUTTON,
    GUI_WIDGET_LABEL,
    GUI_WIDGET_INPUT,
    GUI_WIDGET_BOX,
    GUI_WIDGET_ROW,
    GUI_WIDGET_COL,
    GUI_WIDGET_SLIDER,
    GUI_WIDGET_CHECK,
    GUI_WIDGET_CANVAS
} GuiWidgetType;

typedef enum {
    GUI_THEME_LIGHT = 0,
    GUI_THEME_DARK
} GuiTheme;

typedef void (*GuiCallback)(int widget_id, const char *str_val, double num_val, void *userdata);

typedef struct GuiWidget GuiWidget;

/* Runtime lifecycle & headless mode */
void gui_init(void);
void gui_shutdown(void);
void gui_set_headless(bool headless);
bool gui_is_headless(void);
const char *gui_backend_name(void);

/* Widget creation */
int gui_window_create(const char *title, int width, int height);
int gui_button_create(const char *text, GuiCallback on_click, void *userdata);
int gui_label_create(const char *text);
int gui_input_create(const char *placeholder);
int gui_box_create(void);
int gui_row_create(void);
int gui_col_create(void);
int gui_slider_create(double min_val, double max_val, GuiCallback on_change, void *userdata);
int gui_check_create(const char *text, GuiCallback on_change, void *userdata);
int gui_canvas_create(int width, int height);

/* Dialogs */
void gui_alert(const char *message);

/* Widget tree & properties */
bool gui_add_child(int parent_id, int child_id);
bool gui_window_show(int win_id);
bool gui_window_set_theme(int win_id, const char *theme_name);
bool gui_widget_set_text(int widget_id, const char *text);
const char *gui_widget_get_text(int widget_id);
bool gui_widget_set_value(int widget_id, double value);
double gui_widget_get_value(int widget_id);
bool gui_widget_set_pos(int widget_id, int x, int y);
bool gui_widget_get_pos(int widget_id, int *x, int *y);

/* Canvas drawing */
bool gui_canvas_clear(int canvas_id);
bool gui_canvas_rect(int canvas_id, int x, int y, int w, int h, const char *color);
bool gui_canvas_circle(int canvas_id, int x, int y, int r, const char *color);
bool gui_canvas_line(int canvas_id, int x1, int y1, int x2, int y2, const char *color);
bool gui_canvas_text(int canvas_id, int x, int y, const char *text, const char *color);

/* Headless / dry-run testing helpers */
int gui_widget_count(void);
GuiWidgetType gui_widget_type(int widget_id);
bool gui_headless_simulate_click(int widget_id);
bool gui_headless_simulate_change(int widget_id, const char *str_val, double num_val);
const char *gui_headless_last_alert(void);
int gui_headless_draw_count(int canvas_id);

/* Register all df.* GUI native bindings into the SPL VM */
void spl_gui_register(SplVM *vm);

#ifdef __cplusplus
}
#endif

#endif /* SPL_GUI_H */
