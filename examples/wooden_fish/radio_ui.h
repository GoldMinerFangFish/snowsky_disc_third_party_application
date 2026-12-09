#ifndef WOODEN_FISH_RADIO_UI_H
#define WOODEN_FISH_RADIO_UI_H

#include "lvgl/lvgl.h"

void radio_ui_open(lv_obj_t *parent, const lv_font_t *font, bool bluetooth);
void radio_ui_poll(void);
void radio_ui_close(void);

#endif
