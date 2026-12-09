#ifndef UI_H
#define UI_H

#include <stdbool.h>

#include "lvgl/lvgl.h"

void ui_create(void);
void ui_destroy(void);

lv_obj_t *ui_main_screen(void);
const lv_font_t *ui_music_font(void);

void ui_style_screen(lv_obj_t *screen);
lv_obj_t *ui_make_button(lv_obj_t *parent, const char *text, lv_coord_t width,
                         lv_event_cb_t callback, void *data);

void ui_set_status_text(const char *text);
void ui_set_music_enabled(bool enabled);
void ui_audio_ready_changed(void);

void ui_show_volume_popup(void);
void ui_volume_popup_poll(void);

#endif
