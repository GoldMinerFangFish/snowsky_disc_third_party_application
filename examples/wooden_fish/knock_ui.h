#ifndef KNOCK_UI_H
#define KNOCK_UI_H

#include "lvgl/lvgl.h"

/* 木槌落到木鱼上的那一刻回调，界面在这里出声。 */
typedef void (*knock_ui_hit_cb)(void);

void knock_ui_create(lv_obj_t *parent, knock_ui_hit_cb on_hit);

#endif
