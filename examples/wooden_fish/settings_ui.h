#ifndef SETTINGS_UI_H
#define SETTINGS_UI_H

#include <stdbool.h>

#include "disc_hw.h"

void settings_ui_create(void);
void settings_ui_open(void);

void settings_ui_refresh_volume(void);
void settings_ui_audio_state_changed(void);
void settings_ui_feedback(const char *text);

void settings_ui_set_keys_available(bool available);
void settings_ui_key_event(disc_hw_key key, int value);
void settings_ui_key_tick(void);

#endif
