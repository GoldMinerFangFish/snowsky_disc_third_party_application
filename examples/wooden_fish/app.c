#include "app.h"

#include <signal.h>

#include "music.h"

app_state app = {.audio_enabled = true, .volume = 60};

static volatile sig_atomic_t exit_requested;

int app_apply_volume(disc_hw_audio *session, unsigned int percent)
{
    static const unsigned int attenuation_by_step[] = {
        255, 92, 88, 84, 80, 76, 72, 54, 36, 18, 0,
    };
    unsigned int attenuation = attenuation_by_step[percent / APP_SETTING_STEP];
    // 敲击音效和曲目共用同一个 DAC 会话，也共用这一份衰减值。
    music_set_attenuation(attenuation);
    return disc_hw_audio_set_attenuation(session, attenuation, attenuation);
}

int app_set_volume(unsigned int percent)
{
    int result = app_apply_volume(app.audio, percent);
    if (result == 0)
        app.volume = percent;
    return result;
}

void app_request_exit(void)
{
    exit_requested = 1;
}

bool app_exiting(void)
{
    return exit_requested != 0;
}
