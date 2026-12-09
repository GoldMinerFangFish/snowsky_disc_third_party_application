#ifndef APP_STATE_H
#define APP_STATE_H

#include <stdbool.h>

#include "disc_hw.h"

#define APP_SETTING_STEP 10
#define APP_MIN_BRIGHTNESS 10
#define APP_KNOCK_RATE 48000
#define APP_TF_ROOT "/tmp/sdcard"

typedef struct {
    bool audio_enabled;
    bool knock_ready;
    bool audio_error;
    bool poweroff_requested;
    disc_hw_audio *audio;
    unsigned int volume;
} app_state;

extern app_state app;

// 音量只有一份：敲击音效、曲目播放和设置页共用同一个衰减值。
int app_apply_volume(disc_hw_audio *session, unsigned int percent);
int app_set_volume(unsigned int percent);

void app_request_exit(void);
bool app_exiting(void);

#endif
